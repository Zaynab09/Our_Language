#include "vm_internal.h"
#include "zyron/collection.h"

/* Each stream borrows one stable descriptor for the life of the VM. Copy
 * offsets back at both boundaries: a nested call can grow the shared stack,
 * or next() can recursively resume a different stream at a new base. */
static void sync_stack(VM *vm)
{
    vm->generators = (ZyGeneratorStack){.calls = &vm->calls, .values = vm->state.stack,
                                        .top = vm->state.top, .capacity = vm->state.capacity};
}

static ZyIterStatus resume_stream(ZyGeneratorStack *stack, ZyValue *item)
{
    VM *vm = (VM *)stack;
    ZyCallFrame *frame = zy_call_current(&vm->calls);
    const ZyChunk *chunk = (const ZyChunk *)frame->function;
    vm->state.top = stack->top;
    if (!frame->ip) {
        /* zy_stream_create saved just the arguments and nil-filled locals.
         * Apply the same entry convention as a regular CALL on first next. */
        frame->ip = chunk->entry;
        for (size_t i = chunk->fn.arity; i < chunk->fn.local_count; i++)
            vm->state.stack[frame->base + i] = zy_from_object(vm->unset);
    }
    ZyIterStatus status = ZY_ITER_ERROR;
    ZyValueStep step;
    if (zy_vm_reserve(vm, vm->state.top + chunk->max_stack) &&
        zy_vm_run_frames(vm, vm->calls.count - 1, &step)) {
        if (step.action == ZY_YIELD) {
            *item = step.value;
            status = ZY_ITER_OK;
        } else if (step.action == ZY_RETURN) status = ZY_ITER_DONE;
        else zy_exec_error(vm->error, vm->ip, "InternalError: invalid stream action");
    }
    sync_stack(vm);
    vm->stream_status = status;
    return status;
}

bool zy_vm_stream(VM *vm, const ZyChunk *chunk, size_t argc)
{
    const ZyFunction *fn = &chunk->fn;
    if (argc != fn->arity)
        return zy_vm_error(vm, ZY_ERROR_TYPE, "%.100s expects %zu arguments, got %zu",
                           fn->name, fn->arity, argc);
    if (vm->calls.count == ZY_FRAMES_MAX)
        return zy_vm_error(vm, ZY_ERROR_RECURSION, "call stack limit");
    if (!zy_vm_reserve(vm, vm->state.top - argc + fn->local_count)) return false;
    sync_stack(vm);
    ZyValue result;
    if (zy_stream_create(vm->state.heap, &vm->generators, fn, argc,
                         resume_stream, &result) != ZY_ITER_OK)
        return zy_vm_error(vm, ZY_ERROR_MEMORY, "creating stream");
    /* The validator requires exactly one temporary before EMIT. After
     * removing it, only the callee and local slots need to be resumed. */
    if (vm->stream_slots < fn->local_count + 1) vm->stream_slots = fn->local_count + 1;
    vm->state.top = vm->generators.top;
    vm->state.stack[vm->state.top++] = result;
    return true;
}

bool zy_vm_advance(VM *vm, ZyValue *item, bool *done)
{
    size_t slot = vm->state.top - 1;
    ZyValue cursor = vm->state.stack[slot];
    if (cursor.tag != ZY_VALUE_OBJECT ||
        (zy_object_kind(cursor) != ZY_OBJ_STREAM && zy_object_kind(cursor) != ZY_OBJ_ITERATOR))
        return zy_vm_error(vm, ZY_ERROR_TYPE, "next expects an iterator or stream");

    ZyIterStatus status;
    if (zy_object_kind(cursor) == ZY_OBJ_STREAM) {
        /* Keep the handle on the traced caller stack throughout the callback. */
        if (vm->stream_depth >= 64 || vm->calls.count == ZY_FRAMES_MAX)
            return zy_vm_error(vm, ZY_ERROR_RECURSION, "stream nesting limit");
        size_t need = vm->state.top + vm->stream_slots;
        if (!zy_vm_reserve(vm, need > ZY_EXEC_MAX_SLOTS ? ZY_EXEC_MAX_SLOTS : need)) return false;
        sync_stack(vm);
        size_t ip = vm->ip;
        vm->stream_depth++;
        vm->stream_status = ZY_ITER_DONE;
        status = zy_next(cursor, item);
        vm->stream_depth--;
        vm->ip = ip;
        vm->state.top = vm->generators.top;
        if (status == ZY_ITER_ERROR) {
            /* The callback already supplied the original Fault. Failure
             * after a successful emit means the frame could not be saved. */
            if (vm->stream_status == ZY_ITER_ERROR) return false;
            if (vm->stream_status == ZY_ITER_OK)
                return zy_vm_error(vm, ZY_ERROR_MEMORY, "suspending stream");
            return zy_vm_error(vm, ZY_ERROR_RUNTIME, "cannot resume stream");
        }
    } else status = zy_next(cursor, item);

    if (status != ZY_ITER_OK && status != ZY_ITER_DONE)
        return zy_vm_error(vm, ZY_ERROR_RUNTIME, "iteration failed");
    *done = status == ZY_ITER_DONE;
    return true;
}

static bool next_item(VM *vm, bool loop, size_t done)
{
    size_t slot = vm->state.top - 1;
    ZyValue item;
    bool exhausted;
    if (!zy_vm_advance(vm, &item, &exhausted)) return false;
    if (!exhausted) {
        vm->state.stack[slot] = item;
        return true;
    }
    if (!loop) return zy_vm_error(vm, ZY_ERROR_STOP_ITERATION, "iterator exhausted");
    vm->state.top = slot;
    zy_call_current(&vm->calls)->ip = done;
    return true;
}

static bool iterator(VM *vm)
{
    ZyValue *source = &vm->state.stack[vm->state.top - 1];
    if (source->tag != ZY_VALUE_OBJECT)
        return zy_vm_error(vm, ZY_ERROR_TYPE, "value is not iterable");
    switch (zy_object_kind(*source)) {
    case ZY_OBJ_ITERATOR: return true;
    case ZY_OBJ_STREAM: case ZY_OBJ_LIST: case ZY_OBJ_TUPLE: case ZY_OBJ_VECTOR:
    case ZY_OBJ_MAP: case ZY_OBJ_SET: case ZY_OBJ_SPAN:
        break;
    default: return zy_vm_error(vm, ZY_ERROR_TYPE, "value is not iterable");
    }
    ZyValue result;
    if (zy_iter(vm->state.heap, *source, &result) != ZY_ITER_OK)
        return zy_vm_error(vm, ZY_ERROR_MEMORY, "creating iterator");
    *source = result;
    return true;
}

static bool span(VM *vm, size_t count)
{
    ZyValue *args = vm->state.stack + vm->state.top - count;
    for (size_t i = 0; i < count; i++)
        if (args[i].tag != ZY_VALUE_WHOLE)
            return zy_vm_error(vm, ZY_ERROR_TYPE, "span expects whole numbers");
    ZyNumberSpan range;
    int64_t step = count == 3 ? args[2].as.whole : 1;
    if (zy_span_new(args[0].as.whole, args[1].as.whole, step, &range) != ZY_COLL_OK)
        return zy_vm_error(vm, ZY_ERROR_VALUE, "span step cannot be zero");
    ZyGcObject *owner = zy_heap_alloc(vm->state.heap, sizeof(ZySpanObject), NULL, NULL);
    if (!owner) return zy_vm_error(vm, ZY_ERROR_MEMORY, "creating span");
    ZySpanObject *value = zy_gc_data(owner);
    *value = (ZySpanObject){.header.kind = ZY_OBJ_SPAN, .span = range};
    args[0] = zy_from_object(owner);
    vm->state.top -= count - 1;
    return true;
}

bool zy_vm_iteration(VM *vm, ZyOpcode op, size_t argument)
{
    switch (op) {
    case ZY_BC_SPAN: return span(vm, argument);
    case ZY_BC_ITER: return iterator(vm);
    case ZY_BC_NEXT: case ZY_BC_NEXT_OR_JUMP:
        return next_item(vm, op == ZY_BC_NEXT_OR_JUMP, argument);
    default: return zy_exec_error(vm->error, vm->ip, "InternalError: unknown iteration opcode");
    }
}
