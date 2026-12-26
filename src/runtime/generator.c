#include "zyron/generator.h"
#include "zyron/suspend.h"
#include "iterator_internal.h"

typedef enum { CREATED, RUNNING, SUSPENDED, CLOSED } StreamState;

typedef struct {
    ZyObject header;
    ZyHeap *heap;
    ZyGeneratorStack *stack;
    ZyGeneratorRun run;
    ZyGcObject *paused;
    StreamState state;
    ZyIterStatus terminal;
} ZyStream;

static void trace_stream(const void *data, ZyVisit visit, void *context)
{
    const ZyStream *stream = data;
    if (stream->paused) visit(stream->paused, context);
}

ZyIterStatus zy_stream_create(ZyHeap *heap, ZyGeneratorStack *stack,
                              const ZyFunction *function, size_t argc,
                              ZyGeneratorRun run, ZyValue *out)
{
    if (!heap || !stack || !stack->calls || !stack->values || !function ||
        !run || !out || argc != function->arity || function->local_count < argc ||
        stack->top <= argc || stack->top > stack->capacity ||
        function->local_count > stack->capacity - (stack->top - argc))
        return ZY_ITER_ERROR;

    size_t original_top = stack->top;
    ZyGcObject *owner = zy_heap_alloc(heap, sizeof(ZyStream), trace_stream, NULL);
    if (!owner) return ZY_ITER_ERROR;
    ZyStream *stream = zy_gc_data(owner);
    *stream = (ZyStream){.header.kind = ZY_OBJ_STREAM, .heap = heap,
        .stack = stack, .run = run, .state = CREATED};
    if (zy_call_enter(stack->calls, function, argc, &stack->top) != ZY_CALL_OK)
        return ZY_ITER_ERROR;
    for (size_t i = original_top; i < stack->top; i++) stack->values[i] = zy_nil();
    stream->paused = zy_frame_suspend(heap, stack->calls, stack->values, &stack->top);
    if (!stream->paused) {
        zy_call_leave(stack->calls);
        stack->top = original_top;
        return ZY_ITER_ERROR;
    }
    *out = zy_from_object(owner);
    return ZY_ITER_OK;
}

ZyIterStatus zy_stream_next(ZyGcObject *owner, ZyValue *out)
{
    ZyStream *stream = zy_gc_data(owner);
    if (stream->state == CLOSED) return stream->terminal;
    if (stream->state == RUNNING) return ZY_ITER_ERROR;

    ZyGeneratorStack *stack = stream->stack;
    const ZySuspendedFrame *saved = zy_gc_data(stream->paused);
    size_t caller_top = stack->top;
    size_t caller_depth = stack->calls->count;
    if (caller_top <= stack->capacity && saved->value_count <= stack->capacity - caller_top &&
        zy_frame_resume(stream->paused, stack->calls, stack->values, &stack->top) == ZY_CALL_OK) {
        stream->paused = NULL;
        stream->state = RUNNING;
        ZyValue item = zy_nil();
        ZyIterStatus status = stream->run(stack, &item);
        if (status == ZY_ITER_OK) {
            stream->paused = zy_frame_suspend(stream->heap, stack->calls,
                                              stack->values, &stack->top);
            if (stream->paused) {
                stream->state = SUSPENDED;
                *out = item;
                return ZY_ITER_OK;
            }
        }
        stack->calls->count = caller_depth;
        stack->top = caller_top;
        stream->terminal = status == ZY_ITER_DONE ? ZY_ITER_DONE : ZY_ITER_ERROR;
    } else {
        stream->terminal = ZY_ITER_ERROR;
    }
    stream->paused = NULL;
    stream->state = CLOSED;
    return stream->terminal;
}
