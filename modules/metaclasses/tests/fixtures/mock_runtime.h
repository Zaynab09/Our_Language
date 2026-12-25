#ifndef ZYRON_MOCK_RUNTIME_H
#define ZYRON_MOCK_RUNTIME_H

#include "zyron/text.h"

/* Test-only heap with deterministic allocation failure; does not implement GC. */
struct ZyHeap {
    ZyGcObject *objects;
    size_t allocations;
    bool fail;
    bool nonleaf;
};
void mock_heap_destroy(ZyHeap *heap);
ZyValue mock_text(ZyHeap *heap, const char *bytes, size_t length);

#endif
