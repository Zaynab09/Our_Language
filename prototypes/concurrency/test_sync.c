#undef NDEBUG
#include "concurrency.h"

#include <assert.h>
#include <stdio.h>

enum { THREADS = 8, STEPS = 20000, MESSAGES = 5000, PRODUCERS = 4, CONSUMERS = 3 };

typedef struct {
    ZyMutex mutex;
    long value;
} Counter;

static void add_many(void *argument)
{
    Counter *counter = argument;
    for (int i = 0; i < STEPS; i++) {
        assert(zy_mutex_lock(&counter->mutex) == ZY_SYNC_OK);
        counter->value++;
        assert(zy_mutex_unlock(&counter->mutex) == ZY_SYNC_OK);
    }
}

static void test_shared_counter(void)
{
    Counter counter = {.value = 0};
    ZyThread threads[THREADS];
    assert(zy_mutex_init(&counter.mutex) == ZY_SYNC_OK);
    for (int i = 0; i < THREADS; i++)
        assert(zy_thread_start(&threads[i], add_many, &counter) == ZY_SYNC_OK);
    for (int i = 0; i < THREADS; i++)
        assert(zy_thread_join(&threads[i]) == ZY_SYNC_OK);
    assert(counter.value == (long)THREADS * STEPS);
    assert(zy_mutex_destroy(&counter.mutex) == ZY_SYNC_OK);
}

static void use_foreign_mutex(void *argument)
{
    assert(zy_mutex_try_lock(argument) == ZY_SYNC_BUSY);
#ifndef __SANITIZE_THREAD__ /* TSan stops the program on this misuse itself */
    assert(zy_mutex_unlock(argument) == ZY_SYNC_NOT_OWNER);
#endif
}

static void test_mutex_misuse(void)
{
    ZyMutex mutex;
    ZyThread thread;
    assert(zy_mutex_init(&mutex) == ZY_SYNC_OK);
#ifndef __SANITIZE_THREAD__
    assert(zy_mutex_unlock(&mutex) == ZY_SYNC_NOT_OWNER);
#endif
    assert(zy_mutex_lock(&mutex) == ZY_SYNC_OK);
    assert(zy_mutex_lock(&mutex) == ZY_SYNC_DEADLOCK);
    assert(zy_thread_start(&thread, use_foreign_mutex, &mutex) == ZY_SYNC_OK);
    assert(zy_thread_join(&thread) == ZY_SYNC_OK);
    assert(zy_mutex_unlock(&mutex) == ZY_SYNC_OK);
    assert(zy_mutex_try_lock(&mutex) == ZY_SYNC_OK);
    assert(zy_mutex_unlock(&mutex) == ZY_SYNC_OK);
    assert(zy_mutex_destroy(&mutex) == ZY_SYNC_OK);

    assert(zy_mutex_init(NULL) == ZY_SYNC_ERROR);
    assert(zy_mutex_lock(NULL) == ZY_SYNC_ERROR);
    assert(zy_thread_start(&thread, NULL, NULL) == ZY_SYNC_ERROR);
}

static void check_foreign_owner(void *argument)
{
    assert(!zy_is_thread_owner(argument));
}

static void test_owner(void)
{
    ZyThreadOwner owner = zy_thread_owner();
    ZyThread thread;
    assert(zy_is_thread_owner(&owner));
    assert(!zy_is_thread_owner(NULL));
    assert(zy_thread_start(&thread, check_foreign_owner, &owner) == ZY_SYNC_OK);
    assert(zy_thread_join(&thread) == ZY_SYNC_OK);
}

typedef struct {
    ZyChannel *channel;
    int producer;
    long count;
    long sum;
} Worker;

typedef struct {
    int producer;
    int number;
} Message;

static void produce(void *argument)
{
    Worker *worker = argument;
    for (int i = 1; i <= MESSAGES; i++) {
        Message message = {worker->producer, i};
        assert(zy_channel_send(worker->channel, &message) == ZY_SYNC_OK);
    }
}

static void consume(void *argument)
{
    Worker *worker = argument;
    int last[PRODUCERS] = {0};
    Message message;
    ZySyncStatus status;
    while ((status = zy_channel_receive(worker->channel, &message)) == ZY_SYNC_OK) {
        /* Each consumer sees the messages of one producer in order. */
        assert(message.number > last[message.producer]);
        last[message.producer] = message.number;
        worker->count++;
        worker->sum += message.number;
    }
    assert(status == ZY_SYNC_CLOSED);
}

static void test_channel_delivery(void)
{
    Message buffer[7];
    ZyChannel channel;
    ZyThread producers[PRODUCERS], consumers[CONSUMERS];
    Worker sending[PRODUCERS], receiving[CONSUMERS];
    assert(zy_channel_init(&channel, buffer, 7, sizeof(Message)) == ZY_SYNC_OK);
    for (int i = 0; i < CONSUMERS; i++) {
        receiving[i] = (Worker){.channel = &channel};
        assert(zy_thread_start(&consumers[i], consume, &receiving[i]) == ZY_SYNC_OK);
    }
    for (int i = 0; i < PRODUCERS; i++) {
        sending[i] = (Worker){.channel = &channel, .producer = i};
        assert(zy_thread_start(&producers[i], produce, &sending[i]) == ZY_SYNC_OK);
    }
    for (int i = 0; i < PRODUCERS; i++)
        assert(zy_thread_join(&producers[i]) == ZY_SYNC_OK);
    assert(zy_channel_close(&channel) == ZY_SYNC_OK);
    long count = 0, sum = 0;
    for (int i = 0; i < CONSUMERS; i++) {
        assert(zy_thread_join(&consumers[i]) == ZY_SYNC_OK);
        count += receiving[i].count;
        sum += receiving[i].sum;
    }
    assert(count == (long)PRODUCERS * MESSAGES);
    assert(sum == (long)PRODUCERS * MESSAGES * (MESSAGES + 1) / 2);
    assert(zy_channel_destroy(&channel) == ZY_SYNC_OK);
}

static void send_until_closed(void *argument)
{
    int item = 2;
    ZySyncStatus status;
    while ((status = zy_channel_send(argument, &item)) == ZY_SYNC_OK)
        ;
    assert(status == ZY_SYNC_CLOSED);
}

static void test_channel_close(void)
{
    int buffer[2];
    int item = 1;
    ZyChannel channel;
    ZyThread thread;
    assert(zy_channel_init(&channel, buffer, 0, sizeof(int)) == ZY_SYNC_ERROR);
    assert(zy_channel_init(&channel, buffer, (size_t)-1, sizeof(int)) == ZY_SYNC_ERROR);
    assert(zy_channel_init(&channel, buffer, 2, sizeof(int)) == ZY_SYNC_OK);
    assert(zy_channel_send(&channel, &item) == ZY_SYNC_OK);
    /* The sender fills the channel and must not hang after close. */
    assert(zy_thread_start(&thread, send_until_closed, &channel) == ZY_SYNC_OK);
    assert(zy_channel_close(&channel) == ZY_SYNC_OK);
    assert(zy_channel_close(&channel) == ZY_SYNC_OK);
    assert(zy_thread_join(&thread) == ZY_SYNC_OK);
    assert(zy_channel_send(&channel, &item) == ZY_SYNC_CLOSED);
    item = 0;
    assert(zy_channel_receive(&channel, &item) == ZY_SYNC_OK && item == 1);
    while (zy_channel_receive(&channel, &item) == ZY_SYNC_OK)
        assert(item == 2);
    assert(zy_channel_receive(&channel, &item) == ZY_SYNC_CLOSED);
    assert(zy_channel_destroy(&channel) == ZY_SYNC_OK);
}

int main(void)
{
    test_shared_counter();
    test_mutex_misuse();
    test_owner();
    test_channel_delivery();
    test_channel_close();
    printf("concurrency: %d threads added exactly %d, %d messages delivered\n", THREADS,
           THREADS * STEPS, PRODUCERS * MESSAGES);
    return 0;
}
