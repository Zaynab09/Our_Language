#ifndef ZY_MEMORY_RUNTIME_ROOTS_H
#define ZY_MEMORY_RUNTIME_ROOTS_H

#include "async.h"
#include "memory/gc.h"
#include "zyron/value.h"

/* Optional adapters for the current frame and scheduler prototypes.
 * The standalone memory library has no dependency on either module. */
typedef struct {
    ZyValue *values;
    size_t top;
} ZyGcValueStack;

/* Register the stable stack descriptor, not the movable values array.
 * Only initialized slots below top are traced. */
void zy_gc_trace_stack(const void *source, ZyVisit visit, void *context);
void zy_gc_trace_value(const void *source, ZyVisit visit, void *context);

/* Zero-initialize one owner per task. Keep its address stable from start
 * through detach. The coroutine publishes the saved frame in paused before
 * yielding and clears it after restoring the active stack. */
typedef struct {
    ZyTask task;
    ZyGcObject *paused;
    ZyHeap *heap;
    ZyTrace trace_payload;
} ZyGcTask;

/* trace_payload describes both VALUE and ERROR inputs and results. Use
 * zy_gc_trace_value only for stable ZyValue storage, NULL for unmanaged data.
 * All communicating tasks must agree on the representation they exchange. */
bool zy_gc_task_start(ZyHeap *heap, ZyEventLoop *loop, ZyGcTask *owner,
                      ZyCoroutine coroutine, ZyTrace trace_payload);

/* Detach only terminal tasks, after the last consumer of their result.
 * Detachment releases GC roots, not storage owned by the caller. */
bool zy_gc_task_detach(ZyGcTask *owner);

#endif
