#ifndef ZY_ASYNC_FRAME_H
#define ZY_ASYNC_FRAME_H

#define ZY_ASYNC_CALLBACK_RESCUE 1

#include "async.h"
#include "runtime_roots.h"
#include "zyron/suspend.h"

/* Shared VM storage. The VM owns roots below the current call. */
typedef struct {
    ZyHeap *heap;
    ZyCallStack *calls;
    ZyValue *stack;
    size_t top;
    size_t capacity;
} ZyAsyncStack;

typedef struct ZyAsyncFrame ZyAsyncFrame;
typedef ZyStep (*ZyExecute)(ZyAsyncFrame *frame, ZyResult input);

struct ZyAsyncFrame {
    ZyAsyncStack *vm;
    ZyGcObject *paused;
    ZyExecute execute;
    void *context;
    size_t start;
    bool active;
    ZyGcTask *owner;
};

/* Capture the initialized top call. On failure the call remains on the VM.
 * Zero-initialize frame, keep addresses stable until the task terminates.
 * execute must leave the same call on top, with ip past await/yield and
 * the awaited operand removed. It consumes input and owns result payloads.
 * Never schedule or cancel tasks from a GC trace or drop callback. */
bool zy_async_frame(ZyEventLoop *loop, ZyTask *task, ZyAsyncFrame *frame,
                    ZyAsyncStack *vm, ZyExecute execute, void *context);

/* A typed step never borrows a pointer into the operand stack. */
typedef struct {
    ZyAction action;
    ZyTask *target;
    ZyValue value;
} ZyValueStep;

typedef ZyValueStep (*ZyValueExecute)(ZyAsyncStack *vm, void *context,
                                     ZySignal signal, ZyValue input);

typedef struct {
    ZyGcTask gc;
    ZyAsyncFrame frame;
    ZyValueExecute execute;
    void *context;
    ZyValue value;
    const char *failure; /* adapter diagnostic, separate from language errors */
    /* Optional VM dispatcher handles all signals before any unwind. */
    bool dispatch_errors_in_callback;
} ZyValueTask;

/* Zero initialize once. Await &owner->gc.task in the same loop and heap.
 * Keep owner stable until its last consumer has read the result and detached.
 * The callback follows the same stack contract as zy_async_frame. */
bool zy_async_value(ZyEventLoop *loop, ZyValueTask *owner, ZyAsyncStack *vm,
                    ZyValueExecute execute, void *context);
bool zy_async_detach(ZyValueTask *owner);

#endif
