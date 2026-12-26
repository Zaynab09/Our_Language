#include "async.h"
#include <stddef.h>

static void zy_enqueue(ZyTaskQueue *queue, ZyTask *task)
{
    task->next = NULL;
    if (queue->tail) {
        queue->tail->next = task;
    } else {
        queue->head = task;
    }
    queue->tail = task;
}

static ZyTask *zy_pop(ZyTaskQueue *queue)
{
    ZyTask *task = queue->head;
    queue->head = task->next;
    if (!queue->head) {
        queue->tail = NULL;
    }
    task->next = NULL;
    return task;
}

static void zy_remove(ZyTaskQueue *queue, ZyTask *task)
{
    ZyTask *prev = NULL;
    for (ZyTask *node = queue->head; node != task; node = node->next) {
        prev = node;
    }
    if (prev) {
        prev->next = task->next;
    } else {
        queue->head = task->next;
    }
    if (queue->tail == task) {
        queue->tail = prev;
    }
    task->next = NULL;
}

static void zy_set_input(ZyTask *task, ZyResult input)
{
    task->result = task->copy_input ? task->copy_input(task->coroutine.frame, input) : input;
}

static void zy_schedule(ZyTask *task, ZyResult input)
{
    task->state = ZY_READY;
    task->waiting_on = NULL;
    zy_set_input(task, input);
    zy_enqueue(&task->loop->ready, task);
}

bool zy_async(ZyEventLoop *loop, ZyTask *task, ZyCoroutine coroutine)
{
    if (!loop || !task || task->state != ZY_NEW || !coroutine.resume) {
        return false;
    }
    task->loop = loop;
    task->coroutine = coroutine;
    zy_schedule(task, (ZyResult){ZY_START, NULL});
    return true;
}

ZyStep zy_await(ZyTask *target)
{
    return (ZyStep){ZY_AWAIT, target, NULL};
}

static void zy_finish(ZyTask *task, ZyTaskState state, ZyResult result)
{
    task->state = state;
    if (state == ZY_CANCELLED) {
        zy_set_input(task, result);
    } else {
        task->result = result;
    }
    task->waiting_on = NULL;
    if (task->cleanup) {
        task->cleanup(task->coroutine.frame);
        task->cleanup = NULL;
    }
    while (task->waiters.head) {
        zy_schedule(zy_pop(&task->waiters), result);
    }
}

static bool detach(ZyTask *task)
{
    if (!task || (task->state != ZY_READY && task->state != ZY_WAITING)) {
        return false;
    }
    ZyTaskQueue *queue = task->waiting_on ? &task->waiting_on->waiters
                                          : &task->loop->ready;
    if (task->waiting_on || task->state == ZY_READY) zy_remove(queue, task);
    return true;
}

bool zy_wake(ZyTask *task)
{
    if (!task || task->state != ZY_WAITING || task->waiting_on) return false;
    zy_schedule(task, (ZyResult){ZY_START, NULL});
    return true;
}

bool zy_task_interrupt(ZyTask *task)
{
    if (!detach(task)) return false;
    zy_schedule(task, (ZyResult){ZY_CANCEL, NULL});
    return true;
}

bool zy_cancel(ZyTask *task)
{
    if (!detach(task)) return false;
    zy_finish(task, ZY_CANCELLED, (ZyResult){ZY_CANCEL, NULL});
    return true;
}

static void zy_suspend(ZyTask *task, ZyTask *target)
{
    if (!target || target->loop != task->loop ||
        target->payload_domain != task->payload_domain) {
        zy_schedule(task, (ZyResult){ZY_INVALID_WAIT, NULL});
        return;
    }
    /* A task can wait on only one other task. Reject a back edge. */
    for (ZyTask *node = target; node; node = node->waiting_on) {
        if (node == task) {
            zy_schedule(task, (ZyResult){ZY_CYCLE, NULL});
            return;
        }
    }
    if (target->state == ZY_DONE || target->state == ZY_FAILED ||
        target->state == ZY_CANCELLED) {
        zy_schedule(task, target->result);
        return;
    }
    zy_set_input(task, (ZyResult){ZY_START, NULL});
    task->state = ZY_WAITING;
    task->waiting_on = target;
    zy_enqueue(&target->waiters, task);
}

bool zy_run(ZyEventLoop *loop)
{
    do {
        if (!zy_run_batch(loop, ~0u)) return false;
    } while (loop->ready.head);
    return true;
}

bool zy_run_batch(ZyEventLoop *loop, unsigned budget)
{
    if (!loop || loop->running) {
        return false;
    }
    loop->running = true;
    while (loop->ready.head && budget--) {
        ZyTask *task = zy_pop(&loop->ready);
        task->state = ZY_RUNNING;
        ZyStep step = task->coroutine.resume(task->coroutine.frame, task->result);
        switch (step.action) {
        case ZY_PARK:
            zy_set_input(task, (ZyResult){ZY_START, NULL});
            task->state = ZY_WAITING;
            break;
        case ZY_ABORT:
            zy_finish(task, ZY_CANCELLED, (ZyResult){ZY_CANCEL, NULL});
            break;
        case ZY_YIELD:
            zy_schedule(task, (ZyResult){ZY_START, NULL});
            break;
        case ZY_AWAIT:
            zy_suspend(task, step.target);
            break;
        case ZY_RETURN:
            zy_finish(task, ZY_DONE, (ZyResult){ZY_VALUE, step.payload});
            break;
        case ZY_THROW:
            zy_finish(task, ZY_FAILED, (ZyResult){ZY_ERROR, step.payload});
            break;
        default:
            zy_finish(task, ZY_FAILED, (ZyResult){ZY_BAD_STEP, NULL});
        }
    }
    loop->running = false;
    return true;
}
