#include "test.h"

#ifdef ZY_TEST_AUDIT
/* GNU ld wraps direct calls in this executable, including the default
 * allocator and the failure-injection allocator. No runtime hooks needed. */
static size_t allocations;
static size_t releases;

void *__real_malloc(size_t bytes);
void __real_free(void *ptr);

void *__wrap_malloc(size_t bytes) {
    void *ptr = __real_malloc(bytes);
    if (ptr) {
        allocations++;
    }
    return ptr;
}

void __wrap_free(void *ptr) {
    if (ptr) {
        releases++;
        ZY_CHECK(releases <= allocations);
    }
    __real_free(ptr);
}
#endif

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

int main(void) {
    const struct {
        const char *name;
        void (*run)(void);
    } tests[] = {
        {"allocator pairing and invalid input", zy_test_raw_memory},
        {"AST lifetime across arena blocks", zy_test_ast_lifetime},
        {"arena overflow and allocation failure", zy_test_arena_failures},
        {"sweep and shutdown release owned buffers", zy_test_heap_cleanup},
        {"heap and root registration failure", zy_test_heap_failures},
        {"mutable roots, aliases and removal", zy_test_root_slots},
        {"reachable and unreachable cycles", zy_test_cycles},
        {"two native owners keep a cycle alive", zy_test_external_refs},
        {"last release while a VM root still reaches the object", zy_test_mixed_roots},
        {"invalid native ownership operations", zy_test_reference_errors},
        {"safe point budget and reset", zy_test_safepoint},
        {"failed marking preserves pending collection", zy_test_safepoint_retry},
        {"moving stack and suspended frames", zy_test_runtime_roots},
        {"foreign edge cancels sweep", zy_test_foreign_edge},
        {"reentrant operations rejected", zy_test_reentry},
        {"deep graph without recursion or allocation", zy_test_deep_graph},
        {"exhaustive three-node reachability", zy_test_graph_oracle}
    };
    size_t count = sizeof(tests) / sizeof(tests[0]);
    for (size_t i = 0; i < count; i++) {
        tests[i].run();
#ifdef ZY_TEST_AUDIT
        ZY_CHECK(allocations == releases);
#endif
        printf("PASS  %s\n", tests[i].name);
    }
    printf("%zu tests passed\n", count);
#ifdef ZY_TEST_AUDIT
    ZY_CHECK(allocations > 0);
    printf("Allocation audit: %zu allocated, %zu freed\n", allocations, releases);
#endif
    return EXIT_SUCCESS;
}
