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
    if (value.tag != ZY_VALUE_OBJECT || zy_vm_builtin(vm, value) != ZY_BUILTIN_COUNT ||
        zy_object_kind(value) != ZY_OBJ_CALLABLE) return NULL;
    const ZyClosure *closure = zy_gc_data(value.as.object);
    /* A stored native method already has a receiver and has no ZyChunk. */
    return zy_vm_collection_method(closure) ? NULL : closure->function;
}

static ZyMember class_member(const VM *vm, ZyValue value)
{
    return (ZyMember){.kind = method_function(vm, value) ? ZY_MEMBER_BYTECODE : ZY_MEMBER_VALUE,
                      .value = value};
}

static bool find_hook(HookContext *ctx, ZyClass *meta, const char *name,
                      ZyValue *method, ZyError *error)
{
    ZyMember member;
    ZyClassStatus status = zy_class_lookup(meta, name, &member);
    if (status == ZY_CLASS_NO_ATTRIBUTE) return true;
    if (status == ZY_CLASS_OK) {
        const ZyFunction *fn = method_function(ctx->vm, member.value);
        if (!fn || ((const ZyChunk *)fn)->is_async || ((const ZyChunk *)fn)->is_stream)
            status = ZY_CLASS_NOT_CALLABLE;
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
        if (!zy_gc_retain(ctx->vm->state.heap, ctx->after.as.object)) {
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

bool zy_vm_blueprint(VM *vm, uint32_t argument)
{
    size_t slot = vm->state.top - zy_class_operands(argument) - zy_opcodes[ZY_BC_BUILD_CLASS].pops;
    size_t next = slot + 1;
    HookContext ctx = {.vm = vm, .name = vm->state.stack[slot]};
    ZyMetaClassSpec spec = {.name = namespace_name(ctx.name),
                            .member_count = argument >> ZY_CLASS_SHIFT};
    if (!spec.name) return class_error(vm, ZY_CLASS_BAD_INPUT);
    if (!zy_vm_location(&vm->state.stack[vm->state.top - 4], spec.name, strlen(spec.name), &spec.span))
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
            members[i].member = class_member(vm, value);
        }
        spec.members = members;
    }

    ZyHeap *heap = vm->state.heap;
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

/* Insert this before the explicit arguments. Only an implicit init keeps
 * its bound method in the callee slot, so RETURN can recover the receiver
 * even if init shadows this or returns a different value. */
bool zy_vm_prepare_method(VM *vm, size_t argc, const ZyChunk **chunk)
{
    size_t slot = vm->state.top - argc - 1;
    ZyValue method = vm->state.stack[slot];
    ZyClass *cls = zy_meta_class_view(method);
    ZyInstance *self = NULL;
    if (cls) {
        if (cls == vm->provisional)
            return zy_vm_error(vm, ZY_ERROR_METACLASS, "cannot instantiate an unfinished class");
        ZyClassStatus status = zy_instance_allocate(cls, &self);
        if (status != ZY_CLASS_OK) return class_error(vm, status);
        status = zy_instance_get(self, "init", &method);
        if (status == ZY_CLASS_NO_ATTRIBUTE) {
            if (argc) return zy_vm_error(vm, ZY_ERROR_TYPE, "%.100s expects 0 arguments, got %zu",
                                         zy_class_name(cls), argc);
            vm->state.stack[slot] = zy_instance_value(self);
            *chunk = NULL;
            return true;
        }
        if (status != ZY_CLASS_OK) return class_error(vm, status);
    }
    ZyValue receiver, closure;
    if (!zy_bound_bytecode(method, &receiver, &closure) ||
        (cls && receiver.as.object != zy_instance_object(self)))
        return zy_vm_error(vm, ZY_ERROR_TYPE, cls ? "init must be a method" : "expected a bound method");
    const ZyFunction *fn = method_function(vm, closure);
    if (!fn || !fn->arity) return zy_vm_error(vm, ZY_ERROR_TYPE, "method requires this");
    if (argc != fn->arity - 1)
        return zy_vm_error(vm, ZY_ERROR_TYPE, "%.100s expects %zu arguments, got %zu",
                           fn->name, fn->arity - 1, argc);
    *chunk = (const ZyChunk *)fn;
    if (cls && ((*chunk)->is_async || (*chunk)->is_stream))
        return zy_vm_error(vm, ZY_ERROR_TYPE, "init must be synchronous and cannot emit");
    if (!zy_vm_reserve(vm, vm->state.top + 1)) return false;
    ZyValue *base = vm->state.stack + slot;
    memmove(base + 2, base + 1, argc * sizeof *base);
    base[0] = cls ? method : closure;
    base[1] = receiver;
    vm->state.top++;
    return true;
}

bool zy_vm_attribute(VM *vm, ZyOpcode op, const char *name)
{
    size_t slot = vm->state.top - (op == ZY_BC_GET_ATTR ? 1u : 2u);
    ZyValue target = vm->state.stack[slot];
    if (target.tag == ZY_VALUE_OBJECT && zy_object_kind(target) == ZY_OBJ_INSTANCE) {
        ZyInstance *self = zy_gc_data(target.as.object);
        ZyClassStatus status;
        if (op == ZY_BC_GET_ATTR) {
            status = zy_instance_get(self, name, &vm->state.stack[slot]);
        } else {
            ZyValue value = vm->state.stack[slot + 1];
            if (vm->provisional && zy_meta_class_view(value) == vm->provisional)
                return zy_vm_error(vm, ZY_ERROR_METACLASS, "cannot publish an unfinished class");
            status = zy_instance_set(self, name, value);
            if (status == ZY_CLASS_OK) vm->state.top = slot;
        }
        if (status == ZY_CLASS_NO_ATTRIBUTE)
            return zy_vm_error(vm, ZY_ERROR_ATTRIBUTE, "%.80s has no attribute '%.80s'",
                               zy_class_name(zy_instance_class(self)), name);
        return status == ZY_CLASS_OK || class_error(vm, status);
    }
    if (target.tag == ZY_VALUE_OBJECT && zy_object_kind(target) == ZY_OBJ_MODULE)
        return zy_vm_export(vm, op, slot, name);
    if (target.tag == ZY_VALUE_OBJECT) {
        ZyObjectKind kind = zy_object_kind(target);
        if (kind == ZY_OBJ_LIST || kind == ZY_OBJ_MAP || kind == ZY_OBJ_SET)
            return zy_vm_bind_collection(vm, op, slot, name);
    }
    ZyClass *cls = zy_meta_class_view(target);
    if (!cls) return zy_vm_error(vm, ZY_ERROR_TYPE, "cannot access attribute '%.80s' on %s",
                                 name, zy_type_name(zy_value_type(target)));
    ZyMember member;
    if (op == ZY_BC_GET_ATTR) {
        ZyClassStatus status = zy_class_lookup(cls, name, &member);
        if (status != ZY_CLASS_OK) return class_error(vm, status);
        vm->state.stack[slot] = member.value;
    } else {
        ZyValue value = vm->state.stack[slot + 1];
        if (vm->provisional && zy_meta_class_view(value) == vm->provisional)
            return zy_vm_error(vm, ZY_ERROR_METACLASS, "cannot publish an unfinished class");
        member = class_member(vm, value);
        ZyClassStatus status = zy_class_define(cls, name, member);
        if (status != ZY_CLASS_OK) return class_error(vm, status);
        vm->state.top = slot;
    }
    return true;
}
