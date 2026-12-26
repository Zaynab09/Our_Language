#include "test.h"

static void *zy_tracked_alloc(void *context, size_t bytes) {
    ZyTracker *tracker = context;
    tracker->calls++;
    if (tracker->fail) {
        return NULL;
    }
    void *ptr = malloc(bytes);
    if (ptr) {
        tracker->live++;
    }
    return ptr;
}

static void zy_tracked_free(void *context, void *ptr) {
    ZyTracker *tracker = context;
    ZY_CHECK(ptr && tracker->live);
    tracker->live--;
    free(ptr);
}

ZyAllocator zy_test_allocator(ZyTracker *tracker) {
    return (ZyAllocator){tracker, zy_tracked_alloc, zy_tracked_free};
}
