#ifndef ZY_ASYNC_H
#define ZY_ASYNC_H

#include <stdbool.h>

typedef struct ZyTask ZyTask;
typedef struct ZyEventLoop ZyEventLoop;

typedef enum {
    ZY_NEW, ZY_READY, ZY_RUNNING, ZY_WAITING,
    ZY_DONE, ZY_FAILED, ZY_CANCELLED
} ZyTaskState;

typedef enum {
    ZY_START, ZY_VALUE, ZY_ERROR, ZY_CANCEL, ZY_INVALID_WAIT, ZY_CYCLE, ZY_BAD_STEP
} ZySignal;

typedef struct {
    ZySignal signal;
    const void *payload;
} ZyResult;

typedef enum { ZY_YIELD, ZY_AWAIT, ZY_RETURN, ZY_THROW, ZY_PARK, ZY_ABORT } ZyAction;

typedef struct {
    ZyAction action;
    ZyTask *target;
    const void *payload;
} ZyStep;

typedef ZyStep (*ZyResume)(void *frame, ZyResult input);

typedef struct {
    ZyResume resume;
    void *frame;
} ZyCoroutine;

typedef struct {
    ZyTask *head;
    ZyTask *tail;
} ZyTaskQueue;

/* Zero-initialize loops and tasks. Keep their addresses stable.
 * The caller owns frames and payloads. Fields are read-only after scheduling.
 * A terminal task retains its result and cannot be restarted. */
struct ZyEventLoop {
    ZyTaskQueue ready;
    bool running;
};

struct ZyTask {
    ZyCoroutine coroutine;
    ZyEventLoop *loop;
    ZyTaskState state;
    ZyResult result;
    ZyTask *waiting_on;
    ZyTaskQueue waiters;
    ZyTask *next;
    /* Optional adapter cleanup, called once on every terminal transition. */
    void (*cleanup)(void *frame);
    /* Non-NULL for typed tasks. Only peers in the same heap can exchange values. */
    const void *payload_domain;
    ZyResult (*copy_input)(void *frame, ZyResult input);
};

bool zy_async(ZyEventLoop *loop, ZyTask *task, ZyCoroutine coroutine);
ZyStep zy_await(ZyTask *target);
/* Parked tasks resume on external readiness. Interrupt delivers cancellation
 * to the coroutine so it can unwind before returning ZY_ABORT. */
bool zy_wake(ZyTask *task);
bool zy_task_interrupt(ZyTask *task);
bool zy_cancel(ZyTask *task);
/* Run at most budget resumptions before polling external sources. */
bool zy_run_batch(ZyEventLoop *loop, unsigned budget);
bool zy_run(ZyEventLoop *loop);

#endif
