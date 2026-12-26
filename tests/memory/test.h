#ifndef ZY_MEMORY_TEST_H
#define ZY_MEMORY_TEST_H

#include "memory/arena.h"
#include "memory/gc.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

/* Keep checks active in release builds too. */
#define ZY_CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

typedef struct {
    size_t live;
    size_t calls;
    bool fail;
} ZyTracker;

ZyAllocator zy_test_allocator(ZyTracker *tracker);

void zy_test_raw_memory(void);
void zy_test_ast_lifetime(void);
void zy_test_arena_failures(void);
void zy_test_heap_cleanup(void);
void zy_test_heap_failures(void);
void zy_test_root_slots(void);
void zy_test_cycles(void);
void zy_test_external_refs(void);
void zy_test_mixed_roots(void);
void zy_test_reference_errors(void);
void zy_test_safepoint(void);
void zy_test_safepoint_retry(void);
void zy_test_runtime_roots(void);
void zy_test_foreign_edge(void);
void zy_test_reentry(void);
void zy_test_deep_graph(void);
void zy_test_graph_oracle(void);

#endif
