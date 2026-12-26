#include "test.h"

#include <stdalign.h>

typedef struct {
    void *buffer;
    size_t *drops;
} ZyBuffer;

static void zy_drop_buffer(void *data, ZyAllocator allocator) {
    ZyBuffer *value = data;
    zy_free(allocator, value->buffer);
    (*value->drops)++;
}

void zy_test_heap_cleanup(void) {
    ZyTracker tracker = {0};
    ZyAllocator allocator = zy_test_allocator(&tracker);
    ZyHeap *heap = zy_heap_create(allocator);
    ZY_CHECK(heap);
    size_t drops = 0;
    ZyGcObject *root = NULL;
    ZY_CHECK(zy_gc_add_root(heap, &root));
    for (int i = 0; i < 2; i++) {
        root = zy_heap_alloc(heap, sizeof(ZyBuffer), NULL, zy_drop_buffer);
        ZY_CHECK(root);
        ZyBuffer *buffer = zy_gc_data(root);
        ZY_CHECK((uintptr_t)buffer % alignof(max_align_t) == 0);
        *buffer = (ZyBuffer){zy_alloc(allocator, 64), &drops};
        ZY_CHECK(buffer->buffer);
    }
    size_t freed;
    ZY_CHECK(zy_gc_collect(heap, &freed) && freed == 1);
    ZY_CHECK(drops == 1 && zy_heap_count(heap) == 1);
    ZY_CHECK(zy_gc_collect(heap, &freed) && freed == 0);
    zy_heap_destroy(heap);
    ZY_CHECK(drops == 2 && tracker.live == 0);
}

void zy_test_heap_failures(void) {
    ZyTracker tracker = {.fail = true};
    ZyAllocator allocator = zy_test_allocator(&tracker);
    ZY_CHECK(!zy_heap_create(allocator));
    tracker.fail = false;
    ZyHeap *heap = zy_heap_create(allocator);
    ZY_CHECK(heap && !zy_gc_data(NULL));
    ZY_CHECK(!zy_heap_alloc(heap, 0, NULL, NULL));
    ZY_CHECK(!zy_heap_alloc(heap, SIZE_MAX, NULL, NULL));
    ZyGcObject *root = zy_heap_alloc(heap, sizeof(int), NULL, NULL);
    ZY_CHECK(root);
    *(int *)zy_gc_data(root) = 77;
    tracker.fail = true;
    ZY_CHECK(!zy_gc_add_root(heap, &root));
    ZY_CHECK(!zy_gc_remove_root(heap, &root));
    ZY_CHECK(!zy_heap_alloc(heap, 16, NULL, NULL));
    ZY_CHECK(zy_heap_count(heap) == 1 && *(int *)zy_gc_data(root) == 77);
    tracker.fail = false;
    ZY_CHECK(zy_gc_add_root(heap, &root));
    ZY_CHECK(zy_heap_alloc(heap, 16, NULL, NULL));
    tracker.fail = true;
    size_t calls = tracker.calls;
    size_t freed;
    ZY_CHECK(zy_gc_collect(heap, &freed) && freed == 1);
    ZY_CHECK(calls == tracker.calls && *(int *)zy_gc_data(root) == 77);
    zy_heap_destroy(heap);
    ZY_CHECK(tracker.live == 0);
}
