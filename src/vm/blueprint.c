#include "vm_internal.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    VM *vm;
    ZyValue name, receiver, before, after;
    bool held_after, failed;
} HookContext;

static bool class_error(VM *vm, ZyClassStatus status)
{
    ZyError diagnostic;
    zy_meta_class_status_error(status, (ZyDiagnosticSpan){0}, &diagnostic);
    return zy_vm_raise(vm, &diagnostic);
}

/* The adapter retains the selected metaclass for the full call. */
static const ZyFunction *method_function(const VM *vm, ZyValue value)
{
    if (value.tag != ZY_VALUE_OBJECT || value.as.object == vm->show ||
        zy_object_kind(value) != ZY_OBJ_CALLABLE) return NULL;
    const ZyClosure *closure = zy_gc_data(value.as.object);
    return closure->function;
}

static bool find_hook(HookContext *ctx, ZyClass *meta, const char *name,
                      ZyValue *method, ZyError *error)
{
    ZyMember member;
    ZyClassStatus status = zy_class_lookup(meta, name, &member);
    if (status == ZY_CLASS_NO_ATTRIBUTE) return true;
    if (status == ZY_CLASS_OK) {
        const ZyFunction *fn = method_function(ctx->vm, member.value);
        if (!fn) status = ZY_CLASS_NOT_CALLABLE;
        else if (fn->arity != 2) status = ZY_CLASS_BAD_ARITY;
        else {
            *method = member.value;
            return true;
        }
    }
    zy_meta_class_status_error(status, (ZyDiagnosticSpan){0}, error);
    return false;
}

static bool run_hook(HookContext *ctx, ZyValue method, ZyValue argument, ZyError *error)
{
    if (zy_vm_hook(ctx->vm, method, ctx->receiver, argument)) return true;
    ctx->failed = true;
    const ZyFault *fault = zy_fault_view(ctx->vm->fault);
    if (fault) *error = fault->diagnostic;
    return false;
}

static bool before_create(void *context, const ZyClassDeclaration *decl, ZyError *error)
{
    (void)decl;
    HookContext *ctx = context;
    return run_hook(ctx, ctx->before, ctx->name, error);
}

static bool after_create(void *context, const ZyClassDeclaration *decl,
                         ZyClass *created, ZyError *error)
{
    (void)decl;
    HookContext *ctx = context;
    ZyClass *outer = ctx->vm->provisional;
    ctx->vm->provisional = created;
    bool ok = run_hook(ctx, ctx->after, zy_class_value(created), error);
    ctx->vm->provisional = outer;
    return ok;
}

static bool resolve(void *context, ZyClass *meta, ZyMetaclassHooks *hooks, ZyError *error)
{
    HookContext *ctx = context;
    ctx->receiver = zy_class_value(meta);
    if (!find_hook(ctx, meta, "before_create", &ctx->before, error) ||
        !find_hook(ctx, meta, "after_create", &ctx->after, error)) return false;
    hooks->context = ctx;
    if (ctx->before.tag != ZY_VALUE_NIL) hooks->before_create = before_create;
    if (ctx->after.tag != ZY_VALUE_NIL) {
        /* before_create can replace this.after_create and trigger GC. The
         * original callback selected for this declaration must stay live. */
        if (!zy_gc_retain(ctx->vm->module->heap, ctx->after.as.object)) {
            zy_error_set(error, ZY_ERROR_INTERNAL, ZY_PHASE_RUNTIME,
                         (ZyDiagnosticSpan){0}, "cannot retain after_create");
            return false;
        }
        ctx->held_after = true;
        hooks->after_create = after_create;
    }
    return true;
}

static const char *namespace_name(ZyValue value)
{
    if (!zy_is_text(value)) return NULL;
    const ZyText *name = zy_text_view(value);
    if (!name->length || memchr(name->bytes, 0, name->length)) return NULL;
    return name->bytes;
}

static bool class_location(const ZyValue *location, ZyMetaClassSpec *spec)
{
    for (size_t i = 0; i < 4; i++) {
        if (location[i].tag != ZY_VALUE_WHOLE || location[i].as.whole < 0 ||
            location[i].as.whole > UINT32_MAX) return false;
    }
    uint32_t start = (uint32_t)location[1].as.whole;
    uint32_t line = (uint32_t)location[2].as.whole;
    uint32_t column = (uint32_t)location[3].as.whole;
    size_t length = strlen(spec->name);
    if (start > ZY_EXEC_MAX_BYTES || length > ZY_EXEC_MAX_BYTES - start ||
        !line || !column || line > start + 1 || column > start + 1) return false;
    uint32_t end = column;
    for (size_t i = 0; i < length; i++)
        if (((unsigned char)spec->name[i] & 0xc0) != 0x80) end++;
    spec->span = (ZyDiagnosticSpan){.source_id = (uint32_t)location[0].as.whole,
                                    .start_byte = start, .end_byte = start + length,
                                    .line = line, .column = column,
                                    .end_line = line, .end_column = end};
    return true;
}

bool zy_vm_blueprint(VM *vm, uint32_t argument)
{
    size_t slot = vm->state.top - zy_class_operands(argument) - zy_opcodes[ZY_BC_BUILD_CLASS].pops;
    size_t next = slot + 1;
    HookContext ctx = {.vm = vm, .name = vm->state.stack[slot]};
    ZyMetaClassSpec spec = {.name = namespace_name(ctx.name),
                            .member_count = argument >> ZY_CLASS_SHIFT};
    if (!spec.name) return class_error(vm, ZY_CLASS_BAD_INPUT);
    if (!class_location(&vm->state.stack[vm->state.top - 4], &spec))
        return zy_exec_error(vm->error, vm->ip, "BytecodeError: invalid class location");
    if (argument & ZY_CLASS_BASE) {
        spec.base = zy_meta_class_view(vm->state.stack[next++]);
        if (!spec.base) return zy_vm_error(vm, ZY_ERROR_TYPE, "expected a base class");
    }
    if (argument & ZY_CLASS_META) {
        spec.metaclass = zy_meta_class_view(vm->state.stack[next++]);
        if (!spec.metaclass) return zy_vm_error(vm, ZY_ERROR_TYPE, "expected a metaclass");
    }
    if (vm->provisional && (spec.base == vm->provisional || spec.metaclass == vm->provisional))
        return zy_vm_error(vm, ZY_ERROR_METACLASS, "cannot inherit from an unfinished class");

    /* Hooks can grow and move the VM stack. Borrow no stack addresses. */
    ZyMetaMember *members = NULL;
    if (spec.member_count) {
        members = calloc(spec.member_count, sizeof *members);
        if (!members) return class_error(vm, ZY_CLASS_OOM);
        for (size_t i = 0; i < spec.member_count; i++) {
            members[i].name = namespace_name(vm->state.stack[next++]);
            ZyValue value = vm->state.stack[next++];
            if (!members[i].name) {
                free(members);
                return class_error(vm, ZY_CLASS_BAD_INPUT);
            }
            if (vm->provisional && zy_meta_class_view(value) == vm->provisional) {
                free(members);
                return zy_vm_error(vm, ZY_ERROR_METACLASS, "cannot publish an unfinished class");
            }
            members[i].member = (ZyMember){.kind = ZY_MEMBER_VALUE, .value = value};
        }
        spec.members = members;
    }

    ZyHeap *heap = vm->module->heap;
    ZyClass *created = NULL;
    ZyError diagnostic;
    bool ok = zy_meta_class_create(heap, &spec, resolve, &ctx, &created, &diagnostic);
    if (ctx.held_after) zy_gc_release(heap, ctx.after.as.object);
    free(members);
    if (!ok) {
        if (!ctx.failed) zy_vm_raise(vm, &diagnostic);
        /* Add context without modifying the original user Fault. */
        if (vm->error) {
            size_t used = strlen(vm->error->message);
            snprintf(vm->error->message + used, sizeof vm->error->message - used,
                     "\n  blueprint %.80s at %u:%u", spec.name, spec.span.line, spec.span.column);
        }
        return false;
    }
    /* The adapter selects and binds the metaclass before after_create.
     * Publish in the traced stack before dropping its external reference. */
    vm->state.stack[slot] = zy_class_value(created);
    vm->state.top = slot + 1;
    if (!zy_meta_class_release(heap, created))
        return zy_vm_error(vm, ZY_ERROR_INTERNAL, "class ownership transfer failed");
    return true;
}

bool zy_vm_attribute(VM *vm, ZyOpcode op, const char *name)
{
    size_t slot = vm->state.top - (op == ZY_BC_GET_ATTR ? 1u : 2u);
    if (vm->state.stack[slot].tag == ZY_VALUE_OBJECT && zy_object_kind(vm->state.stack[slot]) == ZY_OBJ_MODULE)
        return zy_vm_error(vm, ZY_ERROR_ATTRIBUTE, "module exports are unsupported");
    ZyClass *cls = zy_meta_class_view(vm->state.stack[slot]);
    if (!cls) return zy_vm_error(vm, ZY_ERROR_TYPE, "expected a class for attribute %.80s", name);
    ZyMember member;
    if (op == ZY_BC_GET_ATTR) {
        ZyClassStatus status = zy_class_lookup(cls, name, &member);
        if (status != ZY_CLASS_OK) return class_error(vm, status);
        vm->state.stack[slot] = member.value;
    } else {
        ZyValue value = vm->state.stack[slot + 1];
        if (vm->provisional && zy_meta_class_view(value) == vm->provisional)
            return zy_vm_error(vm, ZY_ERROR_METACLASS, "cannot publish an unfinished class");
        member = (ZyMember){.kind = ZY_MEMBER_VALUE, .value = value};
        ZyClassStatus status = zy_class_define(cls, name, member);
        if (status != ZY_CLASS_OK) return class_error(vm, status);
        vm->state.top = slot;
    }
    return true;
}
