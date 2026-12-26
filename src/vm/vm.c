#include "vm_internal.h"
#include "memory/gc.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#ifndef ZY_EXEC_GC_BUDGET
#define ZY_EXEC_GC_BUDGET 65536u
#endif

static const ZyFunction builtin_show = {.name = "show"};
static const ZyFunction builtin_input = {.name = "input"};

static void trace_stack(const void *source, ZyVisit visit, void *context)
{
    const VM *vm = source;
    if (vm->unset) visit(vm->unset, context);
    if (vm->loop) zy_vm_trace_tasks(vm, visit, context);
    if (vm->show) visit(vm->show, context);
    if (vm->input) visit(vm->input, context);
    if (vm->fault.tag == ZY_VALUE_OBJECT) visit(vm->fault.as.object, context);
    for (size_t i = 0; i < ZY_EXEC_MAX_MODULES; i++) {
        if (vm->imports[i]) visit(vm->imports[i], context);
    }
    for (size_t i = 0; i < vm->state.top; i++) {
        ZyValue value = vm->state.stack[i];
        if (value.tag == ZY_VALUE_OBJECT) visit(value.as.object, context);
    }
}

/* Source positions survive exec without access to the original file. Class
 * names can contain UTF-8, while the await and trigger keywords are ASCII. */
bool zy_vm_location(const ZyValue *location, const char *name, size_t length, ZyDiagnosticSpan *span)
{
    for (size_t i = 0; i < 4; i++) {
        if (location[i].tag != ZY_VALUE_WHOLE || location[i].as.whole < 0 ||
            location[i].as.whole > UINT32_MAX) return false;
    }
    uint32_t start = (uint32_t)location[1].as.whole;
    uint32_t line = (uint32_t)location[2].as.whole;
    uint32_t column = (uint32_t)location[3].as.whole;
    if (start > ZY_EXEC_MAX_BYTES || length > ZY_EXEC_MAX_BYTES - start ||
        !line || !column || line > start + 1 || column > start + 1) return false;
    uint32_t end = column;
    for (size_t i = 0; i < length; i++)
        if (!name || ((unsigned char)name[i] & 0xc0) != 0x80) end++;
    *span = (ZyDiagnosticSpan){.source_id = (uint32_t)location[0].as.whole,
                              .start_byte = start, .end_byte = start + length,
                              .line = line, .column = column, .end_line = line, .end_column = end};
    return true;
}

/* A hook may have already raised a fault. Preserve the same object while
 * the adapter rolls back the class and the VM searches for a rescue. */
bool zy_vm_raise(VM *vm, const ZyError *diagnostic)
{
    const char *name = zy_error_fault_name(diagnostic->code);
    if (name && !zy_fault_view(vm->fault)) {
        if (zy_fault_new(vm->module->heap, diagnostic, &vm->fault) != ZY_FAULT_OK)
            return zy_exec_error(vm->error, vm->ip, "MemoryError: allocating fault");
    }
    if (zy_span_valid(diagnostic->span))
        return zy_exec_error(vm->error, vm->ip, "%s: %s at %u:%u",
                             name ? name : "InternalError", diagnostic->message,
                             diagnostic->span.line, diagnostic->span.column);
    return zy_exec_error(vm->error, vm->ip, "%s: %s",
                         name ? name : "InternalError", diagnostic->message);
}

bool zy_vm_error(VM *vm, ZyErrorCode code, const char *format, ...)
{
    ZyError diagnostic = {.code = code, .phase = ZY_PHASE_RUNTIME};
    va_list args;
    va_start(args, format);
    vsnprintf(diagnostic.message, sizeof diagnostic.message, format, args);
    va_end(args);
    return zy_vm_raise(vm, &diagnostic);
}

static bool trigger(VM *vm, ZyDiagnosticSpan span)
{
    ZyFaultStatus status = zy_fault_from_trigger(vm->module->heap, vm->state.stack[vm->state.top - 1],
                                                 span, &vm->fault);
    if (status == ZY_FAULT_BAD_OPERAND)
        return zy_vm_error(vm, ZY_ERROR_TYPE, "trigger expects text or a fault");
    if (status != ZY_FAULT_OK)
        return zy_exec_error(vm->error, vm->ip, "MemoryError: allocating fault");
    return zy_vm_raise(vm, &zy_fault_view(vm->fault)->diagnostic);
}

static bool value_error(VM *vm, ZyValueStatus status)
{
    ZyError diagnostic;
    ZyFaultStatus result = zy_fault_from_value_status(vm->module->heap, status,
                                                      (ZyDiagnosticSpan){0}, &vm->fault,
                                                      &diagnostic);
    if (result == ZY_FAULT_OOM)
        return zy_exec_error(vm->error, vm->ip, "MemoryError: allocating fault");
    if (result != ZY_FAULT_OK)
        return zy_exec_error(vm->error, vm->ip, "InternalError: %s", diagnostic.message);
    return zy_exec_error(vm->error, vm->ip, "%s in %.100s+%zu", zy_exec_value_message(status),
                         zy_call_current(&vm->calls)->function->name, vm->ip);
}

bool zy_vm_reserve(VM *vm, size_t need)
{
    if (need > ZY_EXEC_MAX_SLOTS) {
        return zy_vm_error(vm, ZY_ERROR_RECURSION, "operand stack limit");
    }
    if (need > vm->state.capacity) {
        size_t cap = vm->state.capacity ? vm->state.capacity : 64;
        while (cap < need) cap *= 2;
        ZyValue *stack = realloc(vm->state.stack, cap * sizeof *stack);
        if (!stack) return zy_exec_error(vm->error, vm->ip, "MemoryError: operand stack");
        vm->state.stack = stack;
        vm->state.capacity = cap;
    }
    return true;
}

/* Reserve the validated high-water mark once per call. All frame references
 * are indices, so growth cannot invalidate an enclosing frame. */
static bool enter(VM *vm, const ZyChunk *chunk, size_t argc)
{
    const ZyFunction *fn = &chunk->fn;
    size_t base = vm->state.top - argc;
    if (!zy_vm_reserve(vm, base + fn->local_count + chunk->max_stack)) return false;
    switch (zy_call_enter(&vm->calls, fn, argc, &vm->state.top)) {
    case ZY_CALL_BAD_ARGC:
        return zy_vm_error(vm, ZY_ERROR_TYPE, "%.100s expects %zu arguments, got %zu",
                           fn->name, fn->arity, argc);
    case ZY_CALL_TOO_DEEP:
        return zy_vm_error(vm, ZY_ERROR_RECURSION, "call stack limit");
    case ZY_CALL_OK:
        break;
    }
    zy_call_current(&vm->calls)->ip = chunk->entry;
    for (size_t i = argc; i < fn->local_count; i++)
        vm->state.stack[base + i] = zy_from_object(vm->unset);
    return true;
}

/* Only the first closure over a local needs to box it. Future reads and
 * assignments, including a recursive function's own STORE, use this cell. */
static bool boxed(const VM *vm, ZyValue value)
{
    return value.tag == ZY_VALUE_OBJECT && value.as.object != vm->unset &&
           zy_object_kind(value) == ZY_OBJ_CELL;
}

static ZyValue *binding(VM *vm, ZyValue *slot)
{
    if (!boxed(vm, *slot)) return slot;
    ZyCell *cell = zy_gc_data(slot->as.object);
    return &cell->value;
}

static const ZyClosure *current_closure(const VM *vm, const ZyCallFrame *frame)
{
    return zy_gc_data(vm->state.stack[frame->base - 1].as.object);
}

static bool load_function(VM *vm, const ZyCallFrame *frame, size_t index)
{
    const ZyChunk *child = &vm->chunks[index];
    ZyValue *locals = vm->state.stack + frame->base;
    const ZyCapture *captures = vm->captures ? vm->captures[index] : NULL;
    if (child->capture_count && !captures)
        return zy_exec_error(vm->error, vm->ip, "InternalError: missing closure descriptors");
    for (size_t i = 0; i < child->capture_count; i++) {
        if (!captures[i].from_local) continue;
        ZyValue *slot = &locals[captures[i].index];
        if (boxed(vm, *slot)) continue;
        ZyGcObject *cell = zy_cell_new(vm->module->heap, *slot);
        if (!cell) return value_error(vm, ZY_VAL_OOM);
        *slot = zy_from_object(cell);
    }
    const ZyClosure *parent = child->parent_captures ? current_closure(vm, frame) : NULL;
    ZyGcObject *object = zy_closure_new(vm->module->heap, &child->fn, captures,
                                        child->capture_count, locals, parent);
    if (!object) return value_error(vm, ZY_VAL_OOM);
    vm->state.stack[vm->state.top++] = zy_from_object(object);
    return true;
}

/* One line of standard input as text, without the line break. */
static bool read_line(VM *vm, ZyValue *out)
{
    char *bytes = NULL;
    size_t length = 0, capacity = 0;
    int c;
    if (fflush(vm->out) == EOF) return zy_exec_error(vm->error, vm->ip, "IOError: input failed");
    while ((c = getchar()) != EOF && c != '\n') {
        if (length == capacity) {
            capacity = capacity ? capacity * 2 : 64;
            char *grown = capacity > length ? realloc(bytes, capacity) : NULL;
            if (!grown) {
                free(bytes);
                return value_error(vm, ZY_VAL_OOM);
            }
            bytes = grown;
        }
        bytes[length++] = (char)c;
    }
    if (ferror(stdin) || (c == EOF && !length)) {
        free(bytes);
        return zy_vm_error(vm, ZY_ERROR_RUNTIME, "input: nothing left to read");
    }
    if (length && bytes[length - 1] == '\r') length--;
    ZyValueStatus status = zy_text_new(vm->module->heap, bytes, length, out);
    free(bytes);
    return status == ZY_VAL_OK || value_error(vm, status);
}

static bool call(VM *vm, size_t argc)
{
    size_t slot = vm->state.top - argc - 1;
    ZyValue value = vm->state.stack[slot];
    if (value.tag != ZY_VALUE_OBJECT || zy_object_kind(value) != ZY_OBJ_CALLABLE) {
        return zy_vm_error(vm, ZY_ERROR_TYPE, "value is not callable");
    }
    const ZyClosure *closure = zy_gc_data(value.as.object);
    if (closure->function == &builtin_input) {
        if (argc) return zy_vm_error(vm, ZY_ERROR_TYPE, "input() takes no arguments");
        ZyValue line;
        if (!read_line(vm, &line)) return false;
        vm->state.stack[slot] = line;
        return true;
    }
    if (closure->function != &builtin_show) {
        const ZyChunk *chunk = (const ZyChunk *)closure->function;
        if (chunk->is_stream) return zy_vm_stream(vm, chunk, argc);
        if (chunk->is_async && vm->hook_depth)
            return zy_vm_error(vm, ZY_ERROR_METACLASS, "metaclass hooks must be synchronous");
        if (!enter(vm, chunk, argc)) return false;
        return !chunk->is_async || zy_vm_spawn(vm);
    }

    for (size_t i = slot + 1; i < vm->state.top; i++) {
        ZyValue text;
        ZyValueStatus status = zy_value_to_text(vm->module->heap, vm->state.stack[i], &text);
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
    vm->state.stack[slot] = zy_nil();
    vm->state.top = slot + 1;
    return true;
}

static bool operate(VM *vm, const ZyOpcodeInfo *info)
{
    ZyValue result;
    size_t first = vm->state.top - info->pops;
    ZyValueStatus status = info->pops == 2
        ? zy_value_binary(vm->module->heap, info->operation.binary, vm->state.stack[first],
                          vm->state.stack[first + 1], &result)
        : zy_value_unary(info->operation.unary, vm->state.stack[first], &result);
    if (status != ZY_VAL_OK) return value_error(vm, status);
    vm->state.stack[first] = result;
    vm->state.top = first + 1;
    return true;
}

static ZyValue *local(VM *vm, const ZyCallFrame *frame, size_t index, bool global)
{
    if (vm->globals && (global || frame->function == &vm->chunks[0].fn))
        return &vm->globals[index];
    size_t base = global ? vm->calls.frames[0].base : frame->base;
    return binding(vm, &vm->state.stack[base + index]);
}

static bool execute(VM *vm, size_t first, ZyValueStep *step)
{
    ZyBytecode *module = vm->module;
    ZyDiagnosticSpan span = {0};
    for (;;) {
        ZyCallFrame *frame = zy_call_current(&vm->calls);
        vm->ip = frame->ip;
        /* Hook callbacks re-enter this loop. The adapter holds provisional
         * objects and all live VM operands are in the traced stack prefix. */
        if (!zy_gc_safepoint(module->heap, ZY_EXEC_GC_BUDGET, NULL)) {
            return zy_exec_error(vm->error, vm->ip, "MemoryError: GC failed");
        }
        ZyInstruction ins;
        if (!zy_decode((const ZyChunk *)frame->function, vm->ip, &ins)) {
            return zy_exec_error(vm->error, vm->ip, "BytecodeError: invalid instruction");
        }
        frame->ip = ins.next;
        size_t arg = ins.argument;
        if (ins.op == ZY_BC_SOURCE) {
            vm->state.top -= 4;
            if (!zy_vm_location(&vm->state.stack[vm->state.top], NULL, arg, &span))
                return zy_exec_error(vm->error, vm->ip, "BytecodeError: invalid source position");
            continue;
        }
        switch (ins.op) {
        case ZY_BC_BUILD_LIST:
        case ZY_BC_GET_INDEX:
        case ZY_BC_SET_INDEX:
        case ZY_BC_SPAN:
        case ZY_BC_WITHIN:
        case ZY_BC_ITER:
        case ZY_BC_NEXT:
        case ZY_BC_NEXT_OR_JUMP:
            if (!zy_vm_iteration(vm, ins.op, arg)) return false;
            break;
        case ZY_BC_EMIT:
            if (!step || vm->calls.count != first + 1)
                return zy_exec_error(vm->error, vm->ip, "InternalError: invalid emit boundary");
            *step = (ZyValueStep){ZY_YIELD, NULL, vm->state.stack[--vm->state.top]};
            return true;
        case ZY_BC_AWAIT:
            if (!step || vm->calls.count != first + 1)
                return zy_exec_error(vm->error, vm->ip, "InternalError: invalid await boundary");
            *step = zy_vm_await(vm, vm->state.stack[--vm->state.top], span);
            return true;
        case ZY_BC_CANCEL:
            if (!zy_vm_cancel(vm)) return false;
            break;
        case ZY_BC_ATTEMPT: /* Handlers are indexed once before execution. */
            break;
        case ZY_BC_TRIGGER:
            return trigger(vm, span);
        case ZY_BC_BUILD_CLASS:
            if (!zy_vm_blueprint(vm, ins.argument)) return false;
            break;
        case ZY_BC_GET_ATTR:
        case ZY_BC_SET_ATTR:
            if (!zy_vm_attribute(vm, ins.op, zy_text_view(module->constants[arg])->bytes))
                return false;
            break;
        case ZY_BC_LOAD_CONST:
            vm->state.stack[vm->state.top++] = module->constants[arg];
            break;
        case ZY_BC_CHECK_TYPE: {
            ZyType expected = (ZyType)arg;
            ZyValue *top = &vm->state.stack[vm->state.top - 1];
            ZyValue result;
            ZyValueStatus status = zy_type_coerce(expected, *top, &result);
            if (status == ZY_VAL_BAD_TYPE) {
                return zy_vm_error(vm, ZY_ERROR_TYPE, "expected %s, got %s in %.100s+%zu",
                                   zy_type_name(expected), zy_type_name(zy_value_type(*top)),
                                   frame->function->name, vm->ip);
            }
            if (status != ZY_VAL_OK) return value_error(vm, status);
            *top = result;
            break;
        }
        case ZY_BC_LOAD:
        case ZY_BC_LOAD_CAPTURE:
        case ZY_BC_LOAD_GLOBAL: {
            ZyValue value;
            if (ins.op == ZY_BC_LOAD_CAPTURE) {
                const ZyClosure *closure = current_closure(vm, frame);
                const ZyCell *cell = zy_gc_data(closure->cells[arg]);
                value = cell->value;
            } else {
                value = *local(vm, frame, arg, ins.op == ZY_BC_LOAD_GLOBAL);
            }
            if (value.tag == ZY_VALUE_OBJECT && value.as.object == vm->unset) {
                return zy_vm_error(vm, ZY_ERROR_NAME, "uninitialized slot %zu in %.100s",
                                   arg, frame->function->name);
            }
            vm->state.stack[vm->state.top++] = value;
            break;
        }
        case ZY_BC_STORE: {
            *local(vm, frame, arg, false) = vm->state.stack[--vm->state.top];
            break;
        }
        case ZY_BC_LOAD_FUNC:
            if (!load_function(vm, frame, arg)) return false;
            break;
        case ZY_BC_LOAD_SHOW:
            if (!vm->show)
                vm->show = zy_closure_new(module->heap, &builtin_show, NULL, 0, NULL, NULL);
            if (!vm->show) return value_error(vm, ZY_VAL_OOM);
            vm->state.stack[vm->state.top++] = zy_from_object(vm->show);
            break;
        case ZY_BC_LOAD_INPUT:
            if (!vm->input)
                vm->input = zy_closure_new(module->heap, &builtin_input, NULL, 0, NULL, NULL);
            if (!vm->input) return value_error(vm, ZY_VAL_OOM);
            vm->state.stack[vm->state.top++] = zy_from_object(vm->input);
            break;
        case ZY_BC_IMPORT: {
            const char *name = zy_text_view(module->constants[arg])->bytes;
            if (!vm->import_module) {
                return zy_vm_error(vm, ZY_ERROR_MODULE, "no loader for %s", name);
            }
            size_t id = ZY_EXEC_MAX_MODULES;
            ZyExecError failure = {0};
            if (!vm->import_module(vm->import_context, name, &id, &failure)) {
                /* A child VM has its own heap. Only copy the diagnostic. */
                const char *message = failure.message;
                const char prefix[] = "ImportError: ";
                if (!strncmp(message, prefix, sizeof prefix - 1)) message += sizeof prefix - 1;
                return zy_vm_error(vm, ZY_ERROR_MODULE, "%s", *message ? message : name);
            }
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
            vm->state.stack[vm->state.top++] = zy_from_object(vm->imports[id]);
            break;
        }
        case ZY_BC_POP:
            vm->state.top--;
            break;
        case ZY_BC_DUP:
            vm->state.stack[vm->state.top] = vm->state.stack[vm->state.top - 1];
            vm->state.top++;
            break;
        case ZY_BC_DUP2:
            vm->state.stack[vm->state.top] = vm->state.stack[vm->state.top - 2];
            vm->state.stack[vm->state.top + 1] = vm->state.stack[vm->state.top - 1];
            vm->state.top += 2;
            break;
        case ZY_BC_IS_NIL:
            vm->state.stack[vm->state.top - 1] = zy_logic(vm->state.stack[vm->state.top - 1].tag == ZY_VALUE_NIL);
            break;
        case ZY_BC_JUMP:
            frame->ip = arg;
            break;
        case ZY_BC_JUMP_IF_FALSE: {
            bool truthy;
            ZyValueStatus status = zy_value_truthy(vm->state.stack[--vm->state.top], &truthy);
            if (status != ZY_VAL_OK) return value_error(vm, status);
            if (!truthy) frame->ip = arg;
            break;
        }
        case ZY_BC_CALL:
            if (!call(vm, arg)) return false;
            break;
        case ZY_BC_RETURN: {
            if (step && vm->calls.count == first + 1) {
                /* The scheduler or generator owns the suspended frame. */
                *step = (ZyValueStep){ZY_RETURN, NULL, vm->state.stack[vm->state.top - 1]};
                return true;
            }
            size_t slot = zy_call_leave(&vm->calls);
            vm->state.stack[slot] = vm->state.stack[vm->state.top - 1];
            vm->state.top = slot + 1;
            if (vm->calls.count == first) return true;
            break;
        }
        case ZY_BC_HALT:
            if (step) *step = (ZyValueStep){ZY_RETURN, NULL, zy_nil()};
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

/* Save the relevant frames before returning to native code. An enclosing
 * rescue clears the diagnostic, while the Fault itself stays unchanged. */
static void append_frames(VM *vm, size_t first)
{
    if (!vm->error) return;
    char *text = vm->error->message;
    size_t used = strlen(text);
    for (size_t i = vm->calls.count; i > first; i--) {
        const ZyCallFrame *frame = &vm->calls.frames[i - 1];
        size_t left = sizeof vm->error->message - used;
        int n = snprintf(text + used, left, "\n  at %.100s+%zu",
                         frame->function->name, frame->ip);
        if (n < 0 || (size_t)n >= left) break;
        used += (size_t)n;
    }
}

/* Both synchronous failures and resumed tasks use one handler lookup. The
 * adapter publishes the very same Fault on HANDLED, so never push it twice. */
ZyAsyncRescueStatus zy_vm_dispatch(VM *vm, size_t first, ZySignal signal,
                                   ZyValue input, ZyDiagnosticSpan span)
{
    ZyError diagnostic;
    ZyValue fault = zy_nil();
    ZyAsyncRescueStatus status = zy_async_rescue(&vm->state, first, signal, input,
                                                 span, &fault, &diagnostic);
    switch (status) {
    case ZY_ASYNC_RESCUE_PASS:
        break;
    case ZY_ASYNC_RESCUE_HANDLED:
        vm->fault = zy_nil();
        if (vm->error) *vm->error = (ZyExecError){0};
        break;
    case ZY_ASYNC_RESCUE_UNHANDLED:
        vm->fault = fault;
        /* Keep the full diagnostic and trace of a locally raised error. */
        if (vm->error && !vm->error->message[0]) zy_vm_raise(vm, &diagnostic);
        break;
    case ZY_ASYNC_RESCUE_OOM:
        vm->fault = zy_nil();
        zy_exec_error(vm->error, vm->ip, "MemoryError: allocating async fault");
        break;
    case ZY_ASYNC_RESCUE_INTERNAL:
    case ZY_ASYNC_RESCUE_BAD_ARGUMENT:
        vm->fault = zy_nil();
        zy_exec_error(vm->error, vm->ip, "InternalError: %s", diagnostic.message);
        break;
    }
    return status;
}

/* At a native hook boundary, return to the factory first. Only the outer
 * invocation may unwind the declaration after cleanup has completed. */
bool zy_vm_run_frames(VM *vm, size_t first, ZyValueStep *step)
{
    while (!execute(vm, first, step)) {
        if (!zy_fault_view(vm->fault) ||
            zy_vm_dispatch(vm, first, ZY_ERROR, vm->fault, (ZyDiagnosticSpan){0}) !=
                ZY_ASYNC_RESCUE_HANDLED) {
            append_frames(vm, first);
            return false;
        }
    }
    return true;
}

bool zy_vm_hook(VM *vm, ZyValue method, ZyValue receiver, ZyValue argument)
{
    /* Ordinary calls are iterative. Hooks re-enter C via the factory. */
    if (vm->hook_depth >= 32)
        return zy_vm_error(vm, ZY_ERROR_RECURSION, "metaclass hook nesting limit");
    size_t first = vm->calls.count, top = vm->state.top, ip = vm->ip;
    if (!zy_vm_reserve(vm, top + 3)) return false;
    vm->state.stack[vm->state.top++] = method;
    vm->state.stack[vm->state.top++] = receiver;
    vm->state.stack[vm->state.top++] = argument;
    vm->hook_depth++;
    bool ok = call(vm, 2) && zy_vm_run_frames(vm, first, NULL);
    vm->hook_depth--;
    vm->calls.count = first;
    vm->state.top = top;
    vm->ip = ip;
    return ok;
}

/* Derive the handler tables from validated code, including after a .zybc
 * round trip. Keep them private to this run. Later starts are searched first
 * so an inner rescue wins over the block containing it. */
static bool prepare_frames(VM *vm)
{
    ZyBytecode *module = vm->module;
    vm->unset = zy_cell_new(module->heap, zy_nil());
    if (!vm->unset) return zy_exec_error(vm->error, 0, "MemoryError: local sentinel");
    size_t count = 0;
    for (size_t i = 0; i < module->chunk_count; i++) {
        const ZyChunk *chunk = &module->chunks[i];
        count += chunk->rescue_count;
        if (!chunk->capture_count) continue;
        if (!vm->captures) vm->captures = calloc(module->chunk_count, sizeof *vm->captures);
        if (!vm->captures || !(vm->captures[i] = malloc(chunk->capture_count * sizeof(ZyCapture))))
            return zy_exec_error(vm->error, 0, "MemoryError: closure descriptors");
        size_t ip = 0;
        for (size_t j = 0; j < chunk->capture_count; j++) {
            ZyInstruction ins;
            zy_decode(chunk, ip, &ins);
            vm->captures[i][j] = (ZyCapture){(int)ins.argument, ins.op == ZY_BC_CAPTURE_LOCAL};
            ip = ins.next;
        }
    }
    if (!count) {
        vm->chunks = module->chunks;
        return true;
    }
    vm->chunks = malloc(module->chunk_count * sizeof *vm->chunks);
    vm->handlers = malloc(count * sizeof *vm->handlers);
    if (!vm->chunks || !vm->handlers) {
        zy_exec_error(vm->error, 0, "MemoryError: rescue table");
        return false;
    }
    memcpy(vm->chunks, module->chunks, module->chunk_count * sizeof *vm->chunks);
    for (size_t i = 0; i < module->chunk_count; i++) {
        ZyChunk *chunk = &vm->chunks[i];
        if (!chunk->rescue_count) continue;
        ZyInstruction ins;
        for (size_t ip = 0; ip < chunk->size; ip = ins.next) {
            zy_decode(chunk, ip, &ins);
            if (ins.op == ZY_BC_ATTEMPT) {
                vm->handlers[--count] = (ZyHandler){
                    .start = ins.next, .end = ins.argument, .target = ins.argument
                };
            }
        }
        chunk->fn.handlers = vm->handlers + count;
        chunk->fn.handler_count = chunk->rescue_count;
    }
    return true;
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
    vm->state = (ZyAsyncStack){.heap = module->heap, .calls = &vm->calls};
    vm->out = out;
    vm->error = error;
    vm->import_module = import_module;
    vm->import_context = context;
    vm->state.top = 1; /* The module has a callee slot too. */
    bool ok = prepare_frames(vm) && enter(vm, &vm->chunks[0], 0);
    if (ok) {
        vm->state.stack[0] = zy_nil();
        bool scheduled = vm->chunks[0].has_await;
        for (size_t i = 1; i < module->chunk_count; i++) scheduled |= vm->chunks[i].is_async;
        ok = scheduled ? zy_vm_run_tasks(vm) : zy_vm_run_frames(vm, 0, NULL);
    }
    zy_gc_remove_root(module->heap, vm);
    if (vm->captures) {
        for (size_t i = 0; i < module->chunk_count; i++) free(vm->captures[i]);
        free(vm->captures);
    }
    if (vm->chunks != module->chunks) free(vm->chunks);
    free(vm->handlers);
    free(vm->state.stack);
    free(vm);
    return ok;
}
