#ifndef ZYRON_SUSPEND_H
#define ZYRON_SUSPEND_H

#include "zyron/frame.h"
#include "zyron/value.h"

/* A paused call: the frame and its part of the operand stack, moved to the
 * heap. Its owner (generator or task) must keep it reachable for the GC. */
typedef struct {
    const ZyFunction *function;
    size_t ip;
    size_t value_count; /* 0 after the frame was resumed */
    ZyValue values[];   /* callee, local slots, temporaries */
} ZySuspendedFrame;

/* Pauses the current frame and removes it with its values from the stacks.
 * Pop the emitted or awaited value first. ip must already point to the next
 * instruction. Returns NULL and changes nothing when out of memory.
 * shortcut: allocates on every pause, reuse the object if that gets slow. */
ZyGcObject *zy_frame_suspend(ZyHeap *heap, ZyCallStack *calls,
                             const ZyValue *stack, size_t *stack_top);

/* Continues a paused frame on top of the stacks, at any position. The VM must
 * first make sure value_count slots fit, and push the input value afterwards.
 * Each object can be resumed once. On ZY_CALL_TOO_DEEP nothing changes. */
ZyCallStatus zy_frame_resume(ZyGcObject *suspended, ZyCallStack *calls,
                             ZyValue *stack, size_t *stack_top);

#endif
