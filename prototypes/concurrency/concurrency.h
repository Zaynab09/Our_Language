#ifndef ZY_CONCURRENCY_H
#define ZY_CONCURRENCY_H

/* Synchronization for native code around the VM. ZYRON v0.1 runs one VM with
 * its heap and event loop on one thread, see docs/CONCURRENCY.md. */

#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>

typedef enum {
    ZY_SYNC_OK,
    ZY_SYNC_BUSY,      /* try_lock: another holder */
    ZY_SYNC_DEADLOCK,  /* the calling thread already holds the mutex */
    ZY_SYNC_NOT_OWNER, /* the calling thread does not hold the mutex */
    ZY_SYNC_CLOSED,    /* the channel accepts or has no more messages */
    ZY_SYNC_ERROR      /* invalid argument or system failure */
} ZySyncStatus;

/* Non-recursive mutex that reports misuse instead of hanging. Keep its address
 * stable. Destroy it unlocked, after every user has finished. */
typedef struct {
    pthread_mutex_t handle;
} ZyMutex;

ZySyncStatus zy_mutex_init(ZyMutex *mutex);
ZySyncStatus zy_mutex_destroy(ZyMutex *mutex);
ZySyncStatus zy_mutex_lock(ZyMutex *mutex);
ZySyncStatus zy_mutex_try_lock(ZyMutex *mutex);
ZySyncStatus zy_mutex_unlock(ZyMutex *mutex);

/* Keep the address stable until join. Join every started thread exactly once. */
typedef struct {
    pthread_t handle;
    void (*run)(void *argument);
    void *argument;
} ZyThread;

ZySyncStatus zy_thread_start(ZyThread *thread, void (*run)(void *argument), void *argument);
ZySyncStatus zy_thread_join(ZyThread *thread);

/* Remembers the thread that owns a VM and its heap. */
typedef struct {
    pthread_t thread;
} ZyThreadOwner;

ZyThreadOwner zy_thread_owner(void);
bool zy_is_thread_owner(const ZyThreadOwner *owner);

/* Bounded FIFO that copies messages of item_size bytes between threads.
 * Never send ZyValue, ZyGcObject or other pointers into a heap: they belong
 * to one thread. The caller owns the buffer of capacity * item_size bytes. */
typedef struct {
    ZyMutex mutex;
    pthread_cond_t not_empty;
    pthread_cond_t not_full;
    unsigned char *buffer;
    size_t item_size;
    size_t capacity;
    size_t count;
    size_t head;
    bool closed;
} ZyChannel;

ZySyncStatus zy_channel_init(ZyChannel *channel, void *buffer, size_t capacity, size_t item_size);
/* Only after all threads stopped using the channel. */
ZySyncStatus zy_channel_destroy(ZyChannel *channel);
/* Waits while the channel is full. */
ZySyncStatus zy_channel_send(ZyChannel *channel, const void *item);
/* Waits while the channel is empty. Messages sent before close still arrive. */
ZySyncStatus zy_channel_receive(ZyChannel *channel, void *item);
/* Wakes all waiting threads. Closing twice is allowed. */
ZySyncStatus zy_channel_close(ZyChannel *channel);

#endif
