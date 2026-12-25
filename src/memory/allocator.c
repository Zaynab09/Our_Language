#include "memory/allocator.h"

#include <stdlib.h>

static void *zy_system_alloc(void *context, size_t bytes) {
    (void)context;
    return malloc(bytes);
}

static void zy_system_free(void *context, void *ptr) {
    (void)context;
    free(ptr);
}

ZyAllocator zy_default_allocator(void) {
    return (ZyAllocator){NULL, zy_system_alloc, zy_system_free};
}

void *zy_alloc(ZyAllocator allocator, size_t bytes) {
    if (!bytes || !allocator.allocate || !allocator.release) {
        return NULL;
    }
    return allocator.allocate(allocator.context, bytes);
}

void zy_free(ZyAllocator allocator, void *ptr) {
    if (ptr && allocator.release) {
        allocator.release(allocator.context, ptr);
    }
}
