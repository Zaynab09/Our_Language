#define _POSIX_C_SOURCE 200809L

#include "concurrency.h"

#include <errno.h>
#include <stdint.h>
#include <string.h>

static ZySyncStatus status_of(int error)
{
    switch (error) {
    case 0:
        return ZY_SYNC_OK;
    case EBUSY:
        return ZY_SYNC_BUSY;
    case EDEADLK:
        return ZY_SYNC_DEADLOCK;
    case EPERM:
        return ZY_SYNC_NOT_OWNER;
    default:
        return ZY_SYNC_ERROR;
    }
}

ZySyncStatus zy_mutex_init(ZyMutex *mutex)
{
    pthread_mutexattr_t attributes;
    if (!mutex || pthread_mutexattr_init(&attributes) != 0)
        return ZY_SYNC_ERROR;
    int error = pthread_mutexattr_settype(&attributes, PTHREAD_MUTEX_ERRORCHECK);
    if (error == 0)
        error = pthread_mutex_init(&mutex->handle, &attributes);
    pthread_mutexattr_destroy(&attributes);
    return error == 0 ? ZY_SYNC_OK : ZY_SYNC_ERROR;
}

ZySyncStatus zy_mutex_destroy(ZyMutex *mutex)
{
    return mutex ? status_of(pthread_mutex_destroy(&mutex->handle)) : ZY_SYNC_ERROR;
}

ZySyncStatus zy_mutex_lock(ZyMutex *mutex)
{
    return mutex ? status_of(pthread_mutex_lock(&mutex->handle)) : ZY_SYNC_ERROR;
}

ZySyncStatus zy_mutex_try_lock(ZyMutex *mutex)
{
    return mutex ? status_of(pthread_mutex_trylock(&mutex->handle)) : ZY_SYNC_ERROR;
}

ZySyncStatus zy_mutex_unlock(ZyMutex *mutex)
{
    return mutex ? status_of(pthread_mutex_unlock(&mutex->handle)) : ZY_SYNC_ERROR;
}

static void *thread_main(void *argument)
{
    ZyThread *thread = argument;
    thread->run(thread->argument);
    return NULL;
}

ZySyncStatus zy_thread_start(ZyThread *thread, void (*run)(void *argument), void *argument)
{
    if (!thread || !run)
        return ZY_SYNC_ERROR;
    thread->run = run;
    thread->argument = argument;
    return status_of(pthread_create(&thread->handle, NULL, thread_main, thread));
}

ZySyncStatus zy_thread_join(ZyThread *thread)
{
    return thread ? status_of(pthread_join(thread->handle, NULL)) : ZY_SYNC_ERROR;
}

ZyThreadOwner zy_thread_owner(void)
{
    return (ZyThreadOwner){pthread_self()};
}

bool zy_is_thread_owner(const ZyThreadOwner *owner)
{
    return owner && pthread_equal(owner->thread, pthread_self()) != 0;
}

ZySyncStatus zy_channel_init(ZyChannel *channel, void *buffer, size_t capacity, size_t item_size)
{
    if (!channel || !buffer || capacity == 0 || item_size == 0 || capacity > SIZE_MAX / item_size)
        return ZY_SYNC_ERROR;
    channel->buffer = buffer;
    channel->item_size = item_size;
    channel->capacity = capacity;
    channel->count = 0;
    channel->head = 0;
    channel->closed = false;
    if (zy_mutex_init(&channel->mutex) != ZY_SYNC_OK)
        return ZY_SYNC_ERROR;
    if (pthread_cond_init(&channel->not_empty, NULL) != 0) {
        zy_mutex_destroy(&channel->mutex);
        return ZY_SYNC_ERROR;
    }
    if (pthread_cond_init(&channel->not_full, NULL) != 0) {
        pthread_cond_destroy(&channel->not_empty);
        zy_mutex_destroy(&channel->mutex);
        return ZY_SYNC_ERROR;
    }
    return ZY_SYNC_OK;
}

ZySyncStatus zy_channel_destroy(ZyChannel *channel)
{
    if (!channel)
        return ZY_SYNC_ERROR;
    pthread_cond_destroy(&channel->not_full);
    pthread_cond_destroy(&channel->not_empty);
    return zy_mutex_destroy(&channel->mutex);
}

ZySyncStatus zy_channel_send(ZyChannel *channel, const void *item)
{
    if (!channel || !item)
        return ZY_SYNC_ERROR;
    ZySyncStatus status = zy_mutex_lock(&channel->mutex);
    if (status != ZY_SYNC_OK)
        return status;
    /* A loop, because a wait may end without a signal. */
    while (!channel->closed && channel->count == channel->capacity)
        pthread_cond_wait(&channel->not_full, &channel->mutex.handle);
    if (channel->closed) {
        status = ZY_SYNC_CLOSED;
    } else {
        /* head and count never exceed capacity, so compare without overflow. */
        size_t free_after_head = channel->capacity - channel->head;
        size_t tail = channel->count < free_after_head ? channel->head + channel->count
                                                       : channel->count - free_after_head;
        memcpy(channel->buffer + tail * channel->item_size, item, channel->item_size);
        channel->count++;
        pthread_cond_signal(&channel->not_empty);
    }
    zy_mutex_unlock(&channel->mutex);
    return status;
}

ZySyncStatus zy_channel_receive(ZyChannel *channel, void *item)
{
    if (!channel || !item)
        return ZY_SYNC_ERROR;
    ZySyncStatus status = zy_mutex_lock(&channel->mutex);
    if (status != ZY_SYNC_OK)
        return status;
    while (!channel->closed && channel->count == 0)
        pthread_cond_wait(&channel->not_empty, &channel->mutex.handle);
    if (channel->count == 0) {
        status = ZY_SYNC_CLOSED;
    } else {
        memcpy(item, channel->buffer + channel->head * channel->item_size, channel->item_size);
        channel->head = channel->head + 1 == channel->capacity ? 0 : channel->head + 1;
        channel->count--;
        pthread_cond_signal(&channel->not_full);
    }
    zy_mutex_unlock(&channel->mutex);
    return status;
}

ZySyncStatus zy_channel_close(ZyChannel *channel)
{
    if (!channel)
        return ZY_SYNC_ERROR;
    ZySyncStatus status = zy_mutex_lock(&channel->mutex);
    if (status != ZY_SYNC_OK)
        return status;
    channel->closed = true;
    pthread_cond_broadcast(&channel->not_empty);
    pthread_cond_broadcast(&channel->not_full);
    return zy_mutex_unlock(&channel->mutex);
}
