#include "zyron/bytecode.h"
#include "zyron/closure.h"
#include "memory/gc.h"

#include <stdlib.h>

#ifndef ZY_EXEC_GC_BUDGET
#define ZY_EXEC_GC_BUDGET 65536u
#endif

static const ZyFunction builtin_show = {.name = "show"};

typedef struct {
    ZyBytecode *module;
    ZyCallStack calls;
    ZyValue *stack;
    size_t top, capacity;
    bool initialized[ZY_EXEC_MAX_SLOTS]; /* only checked for locals, nil is a value */
    ZyGcObject *show;
    ZyGcObject *imports[ZY_EXEC_MAX_MODULES];
    FILE *out;
    ZyExecError *error;
    size_t ip;
} VM;

static void trace_stack(const void *source, ZyVisit visit, void *context)
{
    const VM *vm = source;
    if (vm->show) visit(vm->show, context);
    for (size_t i = 0; i < ZY_EXEC_MAX_MODULES; i++) {
        if (vm->imports[i]) visit(vm->imports[i], context);
    }
    for (size_t i = 0; i < vm->top; i++) {
        ZyValue value = vm->stack[i];
        if (value.tag == ZY_VALUE_OBJECT) visit(value.as.object, context);
    }
}

static bool value_error(VM *vm, ZyValueStatus status)
{
    return zy_exec_error(vm->error, vm->ip, "%s in %.100s+%zu", zy_exec_value_message(status),
                         zy_call_current(&vm->calls)->function->name, vm->ip);
}

/* Reserve the validated high-water mark once per call. All frame references
 * are indices, so growth cannot invalidate an enclosing frame. */
static bool enter(VM *vm, const ZyChunk *chunk, size_t argc)
{
    const ZyFunction *fn = &chunk->fn;
    size_t base = vm->top - argc;
    size_t need = base + fn->local_count + chunk->max_stack;
    if (need > ZY_EXEC_MAX_SLOTS) {
        return zy_exec_error(vm->error, vm->ip, "StackError: operand stack limit");
    }
    if (need > vm->capacity) {
        size_t cap = vm->capacity ? vm->capacity : 64;
        while (cap < need) cap *= 2;
        ZyValue *stack = realloc(vm->stack, cap * sizeof *stack);
        if (!stack) return zy_exec_error(vm->error, vm->ip, "MemoryError: operand stack");
        vm->stack = stack;
        vm->capacity = cap;
    }
    switch (zy_call_enter(&vm->calls, fn, argc, &vm->top)) {
    case ZY_CALL_BAD_ARGC:
        return zy_exec_error(vm->error, vm->ip, "TypeError: %.100s expects %zu arguments, got %zu",
                             fn->name, fn->arity, argc);
    case ZY_CALL_TOO_DEEP:
        return zy_exec_error(vm->error, vm->ip, "RecursionError: call stack limit");
    case ZY_CALL_OK:
        break;
    }
    for (size_t i = 0; i < fn->local_count; i++) {
        vm->initialized[base + i] = i < argc;
        if (i >= argc) vm->stack[base + i] = zy_nil();
    }
    return true;
}

static bool call(VM *vm, size_t argc)
{
    size_t slot = vm->top - argc - 1;
    ZyValue value = vm->stack[slot];
    if (value.tag != ZY_VALUE_OBJECT || zy_object_kind(value) != ZY_OBJ_CALLABLE) {
        return zy_exec_error(vm->error, vm->ip, "TypeError: value is not callable");
    }
    const ZyClosure *closure = zy_gc_data(value.as.object);
    if (closure->function != &builtin_show) {
        return enter(vm, (const ZyChunk *)closure->function, argc);
    }

    for (size_t i = slot + 1; i < vm->top; i++) {
        ZyValue text;
        ZyValueStatus status = zy_value_to_text(vm->module->heap, vm->stack[i], &text);
        if (status != ZY_VAL_OK) return value_error(vm, status);
        const ZyText *view = zy_text_view(text);
        if ((i > slot + 1 && fputc(' ', vm->out) == EOF) ||
            fwrite(view->bytes, 1, view->length, vm->out) != view->length) {
            return zy_exec_error(vm->error, vm->ip, "IOError: show failed");
        }
    }
    if (fputc('\n', vm->out) == EOF) {
        return zy_exec_error(vm->error, vm->ip, "IOError: show failed");
    }
    vm->stack[slot] = zy_nil();
    vm->top = slot + 1;
    return true;
}

static bool operate(VM *vm, const ZyOpcodeInfo *info)
{
    ZyValue result;
    size_t first = vm->top - info->pops;
    ZyValueStatus status = info->pops == 2
        ? zy_value_binary(vm->module->heap, info->operation.binary, vm->stack[first],
                          vm->stack[first + 1], &result)
        : zy_value_unary(info->operation.unary, vm->stack[first], &result);
    if (status != ZY_VAL_OK) return value_error(vm, status);
    vm->stack[first] = result;
    vm->top = first + 1;
    return true;
}

static bool execute(VM *vm, ZyImport import_module, void *context)
{
    ZyBytecode *module = vm->module;
    vm->top = 1; /* module has a callee slot too */
    if (!enter(vm, &module->chunks[0], 0)) return false;
    vm->stack[0] = zy_nil();
    for (;;) {
        ZyCallFrame *frame = zy_call_current(&vm->calls);
        vm->ip = frame->ip;
        /* No GC inside an instruction. At this point every live value is
         * in the pool, a registered root or the published stack prefix. */
        if (!zy_gc_safepoint(module->heap, ZY_EXEC_GC_BUDGET, NULL)) {
            return zy_exec_error(vm->error, vm->ip, "MemoryError: GC failed");
        }
        ZyInstruction ins;
        if (!zy_decode((const ZyChunk *)frame->function, vm->ip, &ins)) {
            return zy_exec_error(vm->error, vm->ip, "BytecodeError: invalid instruction");
        }
        frame->ip = ins.next;
        size_t arg = ins.argument;
        switch (ins.op) {
        case ZY_BC_LOAD_CONST:
            vm->stack[vm->top++] = module->constants[arg];
            break;
        case ZY_BC_CHECK_TYPE: {
            ZyType expected = (ZyType)arg;
            ZyValue *top = &vm->stack[vm->top - 1];
            ZyValue result;
            ZyValueStatus status = zy_type_coerce(expected, *top, &result);
            if (status == ZY_VAL_BAD_TYPE) {
                return zy_exec_error(vm->error, vm->ip, "TypeError: expected %s, got %s in %.100s+%zu",
                                     zy_type_name(expected), zy_type_name(zy_value_type(*top)),
                                     frame->function->name, vm->ip);
            }
            if (status != ZY_VAL_OK) return value_error(vm, status);
            *top = result;
            break;
        }
        case ZY_BC_LOAD:
        case ZY_BC_LOAD_GLOBAL: {
            size_t slot = (ins.op == ZY_BC_LOAD ? frame->base : vm->calls.frames[0].base) + arg;
            if (!vm->initialized[slot]) {
                return zy_exec_error(vm->error, vm->ip, "NameError: uninitialized slot %zu in %.100s",
                                     arg, frame->function->name);
            }
            vm->stack[vm->top++] = vm->stack[slot];
            break;
        }
        case ZY_BC_STORE: {
            size_t slot = frame->base + arg;
            vm->stack[slot] = vm->stack[--vm->top];
            vm->initialized[slot] = true;
            break;
        }
        case ZY_BC_LOAD_FUNC:
        case ZY_BC_LOAD_SHOW: {
            bool show = ins.op == ZY_BC_LOAD_SHOW;
            const ZyFunction *fn = show ? &builtin_show : &module->chunks[arg].fn;
            ZyGcObject *object = show ? vm->show : NULL;
            if (!object) object = zy_closure_new(module->heap, fn, NULL, 0, NULL, NULL);
            if (!object) return value_error(vm, ZY_VAL_OOM);
            if (show) vm->show = object;
            vm->stack[vm->top++] = zy_from_object(object);
            break;
        }
        case ZY_BC_IMPORT: {
            const char *name = zy_text_view(module->constants[arg])->bytes;
            if (!import_module) {
                return zy_exec_error(vm->error, vm->ip, "ImportError: no loader for %s", name);
            }
            size_t id = ZY_EXEC_MAX_MODULES;
            if (!import_module(context, name, &id, vm->error)) return false;
            if (id >= ZY_EXEC_MAX_MODULES) {
                return zy_exec_error(vm->error, vm->ip, "ImportError: invalid module ID");
            }
            if (!vm->imports[id]) {
                ZyGcObject *object = zy_heap_alloc(module->heap, sizeof(ZyObject), NULL, NULL);
                if (!object) return value_error(vm, ZY_VAL_OOM);
                ZyObject *header = zy_gc_data(object);
                header->kind = ZY_OBJ_MODULE;
                vm->imports[id] = object;
            }
            vm->stack[vm->top++] = zy_from_object(vm->imports[id]);
            break;
        }
        case ZY_BC_POP:
            vm->top--;
            break;
        case ZY_BC_DUP:
            vm->stack[vm->top] = vm->stack[vm->top - 1];
            vm->top++;
            break;
        case ZY_BC_IS_NIL:
            vm->stack[vm->top - 1] = zy_logic(vm->stack[vm->top - 1].tag == ZY_VALUE_NIL);
            break;
        case ZY_BC_JUMP:
            frame->ip = arg;
            break;
        case ZY_BC_JUMP_IF_FALSE: {
            bool truthy;
            ZyValueStatus status = zy_value_truthy(vm->stack[--vm->top], &truthy);
            if (status != ZY_VAL_OK) return value_error(vm, status);
            if (!truthy) frame->ip = arg;
            break;
        }
        case ZY_BC_CALL:
            if (!call(vm, arg)) return false;
            break;
        case ZY_BC_RETURN: {
            size_t slot = zy_call_leave(&vm->calls);
            vm->stack[slot] = vm->stack[vm->top - 1];
            vm->top = slot + 1;
            break;
        }
        case ZY_BC_HALT:
            return true;
        default:
            if (!zy_opcodes[ins.op].spelling) {
                return zy_exec_error(vm->error, vm->ip, "BytecodeError: missing VM operation");
            }
            if (!operate(vm, &zy_opcodes[ins.op])) return false;
            break;
        }
    }
}

bool zy_vm_run(ZyBytecode *module, FILE *out, ZyImport import_module,
               void *context, ZyExecError *error)
{
    if (!out) return zy_exec_error(error, 0, "IOError: missing output");
    if (!zy_validate(module, error)) return false;
    VM *vm = calloc(1, sizeof *vm);
    if (!vm || !zy_gc_add_source(module->heap, vm, trace_stack)) {
        free(vm);
        return zy_exec_error(error, 0, "MemoryError: creating VM");
    }
    vm->module = module;
    vm->out = out;
    vm->error = error;
    bool ok = execute(vm, import_module, context);
    zy_gc_remove_root(module->heap, vm);
    free(vm->stack);
    free(vm);
    return ok;
}
