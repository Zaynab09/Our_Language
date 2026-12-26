#ifndef ZY_MEMORY_GC_TEST_FIXTURE_H
#define ZY_MEMORY_GC_TEST_FIXTURE_H
#include "heap.h"
#include <stdbool.h>
bool zy_gc_retain(ZyHeap *heap, ZyGcObject *object);
bool zy_gc_release(ZyHeap *heap, ZyGcObject *object);
size_t zy_gc_external_refcount(const ZyGcObject *object);
#endif
