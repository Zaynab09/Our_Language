#ifndef ZY_MEMORY_ALLOCATOR_H
#define ZY_MEMORY_ALLOCATOR_H

#include <stddef.h>

/* Custom allocators must provide malloc alignment and a matching release. */
typedef struct {
    void *context;
    void *(*allocate)(void *context, size_t bytes);
    void (*release)(void *context, void *ptr);
} ZyAllocator;

ZyAllocator zy_default_allocator(void);
void *zy_alloc(ZyAllocator allocator, size_t bytes);
void zy_free(ZyAllocator allocator, void *ptr);

#endif
