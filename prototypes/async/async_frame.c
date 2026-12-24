#include "async_frame.h"

static void zy_trace_async(const void *address, ZyVisit visit, void *context)
{
    const ZyAsyncFrame *frame = address;
    if (frame->paused) {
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
    zy_gc_remove_root(frame->vm->heap, frame);
    *frame = (ZyAsyncFrame){0};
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
        return (ZyStep){ZY_THROW, NULL, "async: cannot restore frame"};
    }

    frame->paused = NULL;
    frame->active = true;
    ZyStep step = frame->execute(frame, input);
    frame->active = false;

    /* Only one call can cross a suspension point in this frame API. */
    if (vm->calls->count != depth + 1 || vm->top <= frame->start ||
        vm->top > vm->capacity ||
        zy_call_current(vm->calls)->base != frame->start + 1 ||
        zy_call_current(vm->calls)->function->local_count > vm->top - frame->start - 1) {
        step = (ZyStep){ZY_THROW, NULL, "async: unbalanced VM stack"};
        vm->calls->count = depth;
        vm->top = frame->start;
        return step;
    }
    if (step.action == ZY_AWAIT || step.action == ZY_YIELD) {
        frame->paused = zy_frame_suspend(vm->heap, vm->calls, vm->stack, &vm->top);
        if (frame->paused) {
            return step;
        }
        step = (ZyStep){ZY_THROW, NULL, "async: cannot save frame"};
    }

    vm->top = zy_call_leave(vm->calls);
    return step;
}

bool zy_async_frame(ZyEventLoop *loop, ZyTask *task, ZyAsyncFrame *frame,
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
    /* zy_async is infallible after the checks above in this single-threaded loop. */
    zy_async(loop, task, (ZyCoroutine){zy_resume_async, frame});
    task->cleanup = zy_drop_async;
    return true;
}
