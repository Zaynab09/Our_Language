#include "test.h"

#include <stdalign.h>

void zy_test_raw_memory(void) {
    ZyTracker tracker = {0};
    ZyAllocator allocator = zy_test_allocator(&tracker);
    ZY_CHECK(!zy_alloc(allocator, 0));
    ZyAllocator broken = allocator;
    broken.release = NULL;
    ZY_CHECK(!zy_alloc(broken, 16));
    ZY_CHECK(!zy_alloc((ZyAllocator){0}, 32));
    ZY_CHECK(tracker.calls == 0);
    void *ptr = zy_alloc(allocator, 17);
    ZY_CHECK(ptr && tracker.live == 1);
    zy_free(allocator, NULL);
    zy_free(allocator, ptr);
    ZY_CHECK(tracker.live == 0);
}

void zy_test_ast_lifetime(void) {
    typedef struct {
        int value;
    } Literal;
    ZyTracker tracker = {0};
    ZyAstArena *arena = zy_arena_create(zy_test_allocator(&tracker), 128);
    ZY_CHECK(arena);
    Literal *left = zy_arena_alloc(arena, sizeof(*left));
    ZY_CHECK(left);
    left->value = 10;
    Literal *right = zy_arena_alloc(arena, sizeof(*right));
    ZY_CHECK(right && right != left);
    right->value = 20;
    Literal **args = zy_arena_alloc_array(arena, 2, sizeof(*args));
    ZY_CHECK(args);
    args[0] = left;
    args[1] = right;
    ZY_CHECK(zy_arena_alloc(arena, 1024));
    for (size_t i = 1; i < 64; i++) {
        void *ptr = zy_arena_alloc(arena, i);
        ZY_CHECK(ptr && (uintptr_t)ptr % alignof(max_align_t) == 0);
    }
    ZY_CHECK(args[0]->value + args[1]->value == 30);
    ZY_CHECK(tracker.live > 2);
    zy_arena_reset(arena);
    zy_arena_reset(arena);
    ZY_CHECK(tracker.live == 1);
    ZY_CHECK(zy_arena_alloc(arena, sizeof(Literal)));
    zy_arena_destroy(arena);
    ZY_CHECK(tracker.live == 0);
}

void zy_test_arena_failures(void) {
    ZyTracker tracker = {.fail = true};
    ZyAllocator allocator = zy_test_allocator(&tracker);
    ZY_CHECK(!zy_arena_create(allocator, 0));
    tracker.fail = false;
    ZY_CHECK(!zy_arena_create(allocator, SIZE_MAX));
    ZyAstArena *arena = zy_arena_create(allocator, 0);
    ZY_CHECK(arena);
    size_t calls = tracker.calls;
    ZY_CHECK(!zy_arena_alloc(arena, 0));
    ZY_CHECK(!zy_arena_alloc(arena, SIZE_MAX));
    ZY_CHECK(!zy_arena_alloc(arena, SIZE_MAX - alignof(max_align_t) + 1));
    ZY_CHECK(!zy_arena_alloc_array(arena, SIZE_MAX / 2 + 1, 2));
    ZY_CHECK(!zy_arena_alloc_array(arena, 10, 0));
    ZY_CHECK(tracker.calls == calls);
    int *first = zy_arena_alloc(arena, sizeof(*first));
    ZY_CHECK(first);
    *first = 42;
    tracker.fail = true;
    ZY_CHECK(!zy_arena_alloc(arena, 8192));
    ZY_CHECK(*first == 42);
    ZY_CHECK(zy_arena_alloc(arena, 1));
    zy_arena_destroy(arena);
    ZY_CHECK(tracker.live == 0);
}
