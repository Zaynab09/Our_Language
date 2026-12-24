#ifndef ZY_ASYNC_FRAME_H
#define ZY_ASYNC_FRAME_H

#include "async.h"
#include "memory/gc.h"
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
};

/* Capture the initialized top call. On failure the call remains on the VM.
 * Zero-initialize frame, keep addresses stable until the task terminates.
 * execute must leave the same call on top, with ip past await/yield and
 * the awaited operand removed. It consumes input and owns result payloads.
 * Never schedule or cancel tasks from a GC trace or drop callback. */
bool zy_async_frame(ZyEventLoop *loop, ZyTask *task, ZyAsyncFrame *frame,
                    ZyAsyncStack *vm, ZyExecute execute, void *context);

#endif
