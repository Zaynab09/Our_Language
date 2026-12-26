#include "async.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>

static const int answer = 42;
static const char fault[] = "read failed";
static char trace[4];
static int count;

typedef struct {
    ZyTask *target;
    int pc;
    ZyResult received;
} Reader;

static ZyStep zy_read(void *frame, ZyResult input)
{
    Reader *reader = frame;
    if (reader->pc++ == 0) {
        assert(input.signal == ZY_START);
        return zy_await(reader->target);
    }
    assert(reader->pc == 2);
    reader->received = input;
    return (ZyStep){input.signal == ZY_VALUE ? ZY_RETURN : ZY_THROW,
                    NULL, input.payload};
}

static ZyStep zy_work(void *frame, ZyResult input)
{
    char *label = frame;
    assert(input.signal == ZY_START && count < 4);
    trace[count++] = *label;
    if (*label == 'A' || *label == 'B') {
        *label = *label == 'A' ? 'a' : 'b';
        return (ZyStep){.action = ZY_YIELD};
    }
    return (ZyStep){ZY_RETURN, NULL, &answer};
}

static ZyStep zy_fail(void *frame, ZyResult input)
{
    (void)frame;
    (void)input;
    return (ZyStep){ZY_THROW, NULL, fault};
}

static void zy_add_reader(ZyEventLoop *loop, ZyTask *task, Reader *reader)
{
    assert(zy_async(loop, task, (ZyCoroutine){zy_read, reader}));
}

static void zy_test_progress(void)
{
    ZyEventLoop loop = {0};
    ZyTask a = {0}, b = {0}, first = {0}, second = {0};
    Reader x = {.target = &a}, y = {.target = &a};
    char left = 'A', right = 'B';
    zy_add_reader(&loop, &first, &x);
    zy_add_reader(&loop, &second, &y);
    assert(zy_async(&loop, &a, (ZyCoroutine){zy_work, &left}));
    assert(zy_async(&loop, &b, (ZyCoroutine){zy_work, &right}));
    assert(zy_run(&loop));
    assert(count == 4 && trace[0] == 'A' && trace[1] == 'B');
    assert(trace[2] == 'a' && trace[3] == 'b');
    assert(first.state == ZY_DONE && second.state == ZY_DONE);
    assert(x.received.payload == &answer && y.received.payload == &answer);
    assert(!loop.ready.head && !loop.ready.tail && !a.waiters.head);
}

static void zy_test_errors(void)
{
    ZyEventLoop loop = {0};
    ZyTask source = {0}, early = {0}, late = {0};
    Reader x = {.target = &source}, y = {.target = &source};
    zy_add_reader(&loop, &early, &x);
    assert(zy_async(&loop, &source, (ZyCoroutine){zy_fail, NULL}));
    zy_add_reader(&loop, &late, &y);
    assert(zy_run(&loop));
    assert(early.state == ZY_FAILED && late.state == ZY_FAILED);
    assert(x.received.signal == ZY_ERROR && y.received.signal == ZY_ERROR);
    assert(early.result.payload == fault && late.result.payload == fault);
    assert(!zy_cancel(&source));
}

static ZyStep zy_interrupt(void *frame, ZyResult input)
{
    ZyTask *victim = frame;
    assert(input.signal == ZY_START && victim->state == ZY_WAITING);
    assert(!zy_run(victim->loop));
    assert(zy_cancel(victim) && !zy_cancel(victim));
    return (ZyStep){.action = ZY_RETURN};
}

static void zy_test_cancel(void)
{
    ZyEventLoop loop = {0};
    ZyTask source = {0}, victim = {0}, observer = {0}, stop = {0}, ready = {0};
    Reader x = {.target = &source}, y = {.target = &victim};
    zy_add_reader(&loop, &victim, &x);
    zy_add_reader(&loop, &observer, &y);
    assert(zy_async(&loop, &stop, (ZyCoroutine){zy_interrupt, &victim}));
    assert(zy_async(&loop, &ready, (ZyCoroutine){zy_fail, NULL}));
    assert(zy_async(&loop, &source, (ZyCoroutine){zy_fail, NULL}));
    assert(zy_cancel(&ready));
    assert(zy_run(&loop));
    assert(ready.state == ZY_CANCELLED && victim.state == ZY_CANCELLED);
    assert(x.pc == 1 && y.received.signal == ZY_CANCEL);
    assert(source.state == ZY_FAILED && !source.waiters.tail);
}

static void zy_test_invalid(void)
{
    ZyEventLoop loop = {0}, other = {0};
    ZyTask a = {0}, b = {0}, self = {0}, bad = {0}, foreign = {0};
    Reader x = {.target = &b}, y = {.target = &a};
    Reader z = {.target = &self}, w = {.target = &foreign};
    assert(!zy_run(NULL) && !zy_cancel(NULL));
    assert(!zy_async(&loop, &a, (ZyCoroutine){0}));
    assert(zy_async(&other, &foreign, (ZyCoroutine){zy_fail, NULL}));
    zy_add_reader(&loop, &a, &x);
    zy_add_reader(&loop, &b, &y);
    zy_add_reader(&loop, &self, &z);
    zy_add_reader(&loop, &bad, &w);
    assert(!zy_async(&loop, &a, (ZyCoroutine){zy_fail, NULL}));
    assert(zy_run(&loop));
    assert(y.received.signal == ZY_CYCLE && z.received.signal == ZY_CYCLE);
    assert(x.received.signal == ZY_ERROR && w.received.signal == ZY_INVALID_WAIT);
    assert(zy_cancel(&foreign));
}

int main(void)
{
    zy_test_progress();
    zy_test_errors();
    zy_test_cancel();
    zy_test_invalid();
    puts("async: 4 test groups passed");
    return 0;
}
