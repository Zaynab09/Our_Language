#include "async_frame.h"

static void zy_trace_async(const void *address, ZyVisit visit, void *context)
{
    const ZyAsyncFrame *frame = address;
    if (frame->paused && !frame->owner) {
        visit(frame->paused, context);
    } else if (frame->active) {
        const ZyAsyncStack *vm = frame->vm;
        for (size_t i = frame->start; i < vm->top; ++i) {
            if (vm->stack[i].tag == ZY_VALUE_OBJECT) {
                visit(vm->stack[i].as.object, context);
            }
        }
    }
}

static void zy_drop_async(void *address)
{
    ZyAsyncFrame *frame = address;
    if (frame->owner) {
        frame->owner->paused = NULL;
    }
    zy_gc_remove_root(frame->vm->heap, frame);
    *frame = (ZyAsyncFrame){0};
}

static ZyStep zy_frame_failure(ZyAsyncFrame *frame, const char *reason)
{
    if (!frame->owner) {
        return (ZyStep){ZY_THROW, NULL, reason};
    }
    ZyValueTask *owner = frame->context;
    owner->failure = reason;
    owner->value = zy_nil();
    return (ZyStep){ZY_THROW, NULL, &owner->value};
}

static ZyStep zy_resume_async(void *address, ZyResult input)
{
    ZyAsyncFrame *frame = address;
    ZyAsyncStack *vm = frame->vm;
    const ZySuspendedFrame *saved = zy_gc_data(frame->paused);
    size_t depth = vm->calls->count;
    frame->start = vm->top;
    if (vm->top > vm->capacity || saved->value_count > vm->capacity - vm->top ||
        zy_frame_resume(frame->paused, vm->calls, vm->stack, &vm->top) != ZY_CALL_OK) {
        return zy_frame_failure(frame, "async: cannot restore frame");
    }

    frame->paused = NULL;
    if (frame->owner) {
        frame->owner->paused = NULL;
    }
    frame->active = true;
    ZyStep step = frame->execute(frame, input);
    frame->active = false;

    /* Only one call can cross a suspension point in this frame API. */
    if (vm->calls->count != depth + 1 || vm->top <= frame->start ||
        vm->top > vm->capacity ||
        zy_call_current(vm->calls)->base != frame->start + 1 ||
        zy_call_current(vm->calls)->function->local_count > vm->top - frame->start - 1) {
        step = zy_frame_failure(frame, "async: unbalanced VM stack");
        vm->calls->count = depth;
        vm->top = frame->start;
        return step;
    }
    if (step.action == ZY_AWAIT || step.action == ZY_YIELD || step.action == ZY_PARK) {
        frame->paused = zy_frame_suspend(vm->heap, vm->calls, vm->stack, &vm->top);
        if (frame->paused) {
            if (frame->owner) {
                frame->owner->paused = frame->paused;
            }
            return step;
        }
        step = zy_frame_failure(frame, "async: cannot save frame");
    }

    vm->top = zy_call_leave(vm->calls);
    return step;
}

static bool zy_prepare_frame(ZyEventLoop *loop, ZyTask *task, ZyAsyncFrame *frame,
                    ZyAsyncStack *vm, ZyExecute execute, void *context)
{
    if (!loop || !task || task->state != ZY_NEW || !frame || frame->vm ||
        !vm || !vm->heap || !vm->calls || !vm->stack || !execute ||
        !vm->calls->count || vm->top > vm->capacity) {
        return false;
    }
    const ZyCallFrame *call = zy_call_current(vm->calls);
    if (!call->base || call->base > vm->top || !call->function ||
        call->function->local_count > vm->top - call->base) {
        return false;
    }
    if (!zy_gc_add_source(vm->heap, frame, zy_trace_async)) {
        return false;
    }
    frame->vm = vm;
    frame->execute = execute;
    frame->context = context;
    frame->paused = zy_frame_suspend(vm->heap, vm->calls, vm->stack, &vm->top);
    if (!frame->paused) {
        zy_drop_async(frame);
        return false;
    }
    return true;
}

bool zy_async_frame(ZyEventLoop *loop, ZyTask *task, ZyAsyncFrame *frame,
                    ZyAsyncStack *vm, ZyExecute execute, void *context)
{
    if (!zy_prepare_frame(loop, task, frame, vm, execute, context)) {
        return false;
    }
    /* zy_async is infallible after the checks above in this single-threaded loop. */
    zy_async(loop, task, (ZyCoroutine){zy_resume_async, frame});
    task->cleanup = zy_drop_async;
    return true;
}

/* Copy on wakeup, before the producing task can detach and lose its root. */
static ZyResult zy_copy_input(void *address, ZyResult input)
{
    ZyAsyncFrame *frame = address;
    ZyValueTask *owner = frame->context;
    if (input.signal == ZY_VALUE || input.signal == ZY_ERROR) {
        owner->value = *(const ZyValue *)input.payload;
        input.payload = &owner->value;
    } else {
        owner->value = zy_nil();
    }
    return input;
}

static ZyStep zy_execute_value(ZyAsyncFrame *frame, ZyResult input)
{
    ZyValueTask *owner = frame->context;
    ZyValue value = input.payload ? *(const ZyValue *)input.payload : zy_nil();
    ZyAsyncStack *vm = frame->vm;
    if (input.signal == ZY_ERROR && !owner->dispatch_errors_in_callback) {
        /* The resumed call is the only frame owned by this coroutine. */
        size_t first = vm->calls->count - 1;
        size_t old_top = vm->top;
        if (zy_call_unwind(vm->calls, first, &vm->top)) {
            if (vm->top > old_top || vm->top < frame->start + 1 ||
                vm->top >= vm->capacity) {
                vm->top = old_top;
                return zy_frame_failure(frame, "async: invalid handler stack depth");
            }
            vm->stack[vm->top++] = value;
            /* Dispatch at the handler ip. Do not deliver the same error twice. */
            input.signal = ZY_START;
            value = zy_nil();
        }
    }
    ZyValueStep step = owner->execute(vm, owner->context, input.signal, value);
    if (step.action == ZY_RETURN || step.action == ZY_THROW) {
        owner->value = step.value;
        return (ZyStep){step.action, NULL, &owner->value};
    }
    return (ZyStep){step.action, step.target, NULL};
}

bool zy_async_value(ZyEventLoop *loop, ZyValueTask *owner, ZyAsyncStack *vm,
                    ZyValueExecute execute, void *context)
{
    if (!owner || !execute || owner->gc.heap ||
        !zy_prepare_frame(loop, &owner->gc.task, &owner->frame, vm,
                          zy_execute_value, owner)) {
        return false;
    }
    ZyAsyncFrame *frame = &owner->frame;
    ZyCoroutine coroutine = {zy_resume_async, frame};
    if (!zy_gc_task_start(vm->heap, loop, &owner->gc, coroutine, zy_gc_trace_value)) {
        /* No VM work since suspension: the original call and slots still fit. */
        zy_frame_resume(frame->paused, vm->calls, vm->stack, &vm->top);
        zy_drop_async(frame);
        return false;
    }
    owner->execute = execute;
    owner->context = context;
    frame->owner = &owner->gc;
    owner->gc.paused = frame->paused;
    owner->gc.task.cleanup = zy_drop_async;
    owner->gc.task.payload_domain = vm->heap;
    owner->gc.task.copy_input = zy_copy_input;
    return true;
}

bool zy_async_detach(ZyValueTask *owner)
{
    if (!owner || !zy_gc_task_detach(&owner->gc)) {
        return false;
    }
    owner->gc.task.loop = NULL; /* reject late await after the root is gone */
    owner->gc.task.payload_domain = NULL;
    owner->gc.task.result.payload = NULL;
    owner->value = zy_nil();
    return true;
}
