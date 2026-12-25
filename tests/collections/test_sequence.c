#include "tests.h"

static int list_at(const ZyList *list, size_t i) {
    const void *p = NULL;
    ZY_CHECK(zy_list_get(list, i, &p) == ZY_COLL_OK);
    return *(const int *)p;
}

static const void *list_ptr(const ZyList *list, size_t i) {
    const void *p = NULL;
    ZY_CHECK(zy_list_get(list, i, &p) == ZY_COLL_OK);
    return p;
}

static void expect_list(const ZyList *list, const int *want, size_t count) {
    ZY_CHECK(zy_list_length(list) == count);
    for (size_t i = 0; i < count; i++) ZY_CHECK(list_at(list, i) == want[i]);
}

static void add(ZyList *list, int value) {
    ZY_CHECK(zy_list_append(list, &value) == ZY_COLL_OK);
}

static void list_basics(void) {
    ZyList *list = NULL;
    ZY_CHECK(zy_list_new(INT_TYPE, &list) == ZY_COLL_OK);
    const void *p = NULL;
    int x = 5, removed = -1;
    ZyCollCursor empty = {0};
    ZY_CHECK(zy_list_length(list) == 0);
    ZY_CHECK(zy_list_get(list, 0, &p) == ZY_COLL_INDEX && p == NULL);
    ZY_CHECK(zy_list_set(list, 0, &x) == ZY_COLL_INDEX);
    ZY_CHECK(zy_list_remove(list, 0, &removed) == ZY_COLL_INDEX && removed == -1);
    ZY_CHECK(zy_list_insert(list, 1, &x) == ZY_COLL_INDEX);
    ZY_CHECK(zy_list_next(list, &empty, &p) == ZY_COLL_DONE);
    ZY_CHECK(zy_list_next(list, &empty, &p) == ZY_COLL_DONE);

    size_t growths = 0, capacity = 0;
    for (int i = 0; i < 1000; i++) {
        add(list, i);
        if (zy_list_capacity(list) != capacity) growths++;
        capacity = zy_list_capacity(list);
        ZY_CHECK(capacity >= zy_list_length(list));
    }
    ZY_CHECK(growths < 16);
    for (int i = 0; i < 1000; i++) ZY_CHECK(list_at(list, (size_t)i) == i);
    ZY_CHECK(list_at(list, 0) == 0);
    ZY_CHECK(zy_list_get(list, 1000, &p) == ZY_COLL_INDEX);
    ZY_CHECK(zy_list_get(list, SIZE_MAX, &p) == ZY_COLL_INDEX);
    bool found = false;
    ZY_CHECK(zy_list_contains(list, &x, &found) == ZY_COLL_OK && found);
    x = 5000;
    ZY_CHECK(zy_list_contains(list, &x, &found) == ZY_COLL_OK && !found);
    while (zy_list_length(list) > 0)
        ZY_CHECK(zy_list_remove(list, 0, NULL) == ZY_COLL_OK);

    add(list, 2);
    x = 1;
    ZY_CHECK(zy_list_insert(list, 0, &x) == ZY_COLL_OK);
    x = 4;
    ZY_CHECK(zy_list_insert(list, 2, &x) == ZY_COLL_OK);
    x = 3;
    ZY_CHECK(zy_list_insert(list, 2, &x) == ZY_COLL_OK);
    expect_list(list, (int[]){1, 2, 3, 4}, 4);
    ZY_CHECK(zy_list_remove(list, 1, &removed) == ZY_COLL_OK && removed == 2);
    ZY_CHECK(zy_list_remove(list, 2, &removed) == ZY_COLL_OK && removed == 4);
    ZY_CHECK(zy_list_remove(list, 0, &removed) == ZY_COLL_OK && removed == 1);
    expect_list(list, (int[]){3}, 1);
    zy_list_free(list);
    zy_list_free(NULL);
    ZY_CHECK(zy_test_live_blocks() == 0);
}

static void list_aliasing(void) {
    ZyList *list = NULL;
    ZY_CHECK(zy_list_new(INT_TYPE, &list) == ZY_COLL_OK);
    for (int i = 0; i < 4; i++) add(list, i);
    ZY_CHECK(zy_list_capacity(list) == zy_list_length(list));
    ZY_CHECK(zy_list_append(list, list_ptr(list, 1)) == ZY_COLL_OK); /* reallocates */
    expect_list(list, (int[]){0, 1, 2, 3, 1}, 5);
    ZY_CHECK(zy_list_insert(list, 0, list_ptr(list, 3)) == ZY_COLL_OK); /* shifted */
    expect_list(list, (int[]){3, 0, 1, 2, 3, 1}, 6);
    ZY_CHECK(zy_list_insert(list, 3, list_ptr(list, 3)) == ZY_COLL_OK);
    expect_list(list, (int[]){3, 0, 1, 2, 2, 3, 1}, 7);
    ZY_CHECK(zy_list_insert(list, 6, list_ptr(list, 0)) == ZY_COLL_OK); /* not shifted */
    expect_list(list, (int[]){3, 0, 1, 2, 2, 3, 3, 1}, 8);
    ZY_CHECK(zy_list_insert(list, 2, list_ptr(list, 7)) == ZY_COLL_OK); /* both */
    expect_list(list, (int[]){3, 0, 1, 1, 2, 2, 3, 3, 1}, 9);
    ZY_CHECK(zy_list_set(list, 0, list_ptr(list, 0)) == ZY_COLL_OK);
    ZY_CHECK(zy_list_set(list, 1, list_ptr(list, 4)) == ZY_COLL_OK);
    expect_list(list, (int[]){3, 2, 1, 1, 2, 2, 3, 3, 1}, 9);
    /* removed pointing into the list, at a slot that the shift rewrites */
    int *inside = (int *)(uintptr_t)list_ptr(list, 2);
    ZY_CHECK(zy_list_remove(list, 0, inside) == ZY_COLL_OK);
    expect_list(list, (int[]){2, 1, 3, 2, 2, 3, 3, 1}, 8);
    zy_list_free(list);
    ZY_CHECK(zy_test_live_blocks() == 0);
}

static void list_iteration(void) {
    ZyList *list = NULL;
    ZY_CHECK(zy_list_new(INT_TYPE, &list) == ZY_COLL_OK);
    for (int i = 0; i < 3; i++) add(list, i);
    ZyCollCursor a = {0}, b = {0};
    const void *p = NULL;
    ZY_CHECK(zy_list_next(list, &a, &p) == ZY_COLL_OK && *(const int *)p == 0);
    ZY_CHECK(zy_list_next(list, &a, &p) == ZY_COLL_OK && *(const int *)p == 1);
    ZY_CHECK(zy_list_next(list, &b, &p) == ZY_COLL_OK && *(const int *)p == 0);
    int x = 9;
    ZY_CHECK(zy_list_set(list, 2, &x) == ZY_COLL_OK);
    ZY_CHECK(zy_list_next(list, &a, &p) == ZY_COLL_OK && *(const int *)p == 9);
    ZY_CHECK(zy_list_next(list, &a, &p) == ZY_COLL_DONE);
    ZY_CHECK(zy_list_next(list, &a, &p) == ZY_COLL_DONE);
    add(list, 3);
    ZY_CHECK(zy_list_next(list, &b, &p) == ZY_COLL_CHANGED);
    ZY_CHECK(zy_list_next(list, &b, &p) == ZY_COLL_CHANGED);
    ZyCollCursor c = {0};
    ZY_CHECK(zy_list_next(list, &c, &p) == ZY_COLL_OK);
    ZY_CHECK(zy_list_remove(list, 0, NULL) == ZY_COLL_OK);
    ZY_CHECK(zy_list_next(list, &c, &p) == ZY_COLL_CHANGED);
    zy_list_free(list);
    ZY_CHECK(zy_test_live_blocks() == 0);
}

static void list_failures(void) {
    for (size_t n = 0;; n++) {
        ZyList *list = (ZyList *)&n;
        zy_test_fail_after(n);
        ZyCollStatus status = zy_list_new(INT_TYPE, &list);
        zy_test_fail_never();
        if (status == ZY_COLL_OK) { zy_list_free(list); break; }
        ZY_CHECK(status == ZY_COLL_OOM && list == NULL);
        ZY_CHECK(zy_test_live_blocks() == 0);
    }
    ZyList *list = NULL;
    ZY_CHECK(zy_list_new(INT_TYPE, &list) == ZY_COLL_OK);
    for (int i = 0; i < 100; i++) {
        size_t length = zy_list_length(list), capacity = zy_list_capacity(list);
        size_t at = length / 2;
        zy_test_fail_after(0);
        ZyCollStatus status = zy_list_insert(list, at, &i);
        zy_test_fail_never();
        if (status == ZY_COLL_OOM) {
            ZY_CHECK(length == capacity);
            ZY_CHECK(zy_list_length(list) == length && zy_list_capacity(list) == capacity);
            for (size_t k = 0; k < length; k++) ZY_CHECK(list_at(list, k) < i);
            ZY_CHECK(zy_list_insert(list, at, &i) == ZY_COLL_OK);
        } else {
            ZY_CHECK(status == ZY_COLL_OK);
        }
        ZY_CHECK(list_at(list, at) == i);
    }
    zy_list_free(list);

    ZyItemType huge = {SIZE_MAX, NULL, NULL}; /* refused before malloc */
    ZyList *big = NULL;
    ZY_CHECK(zy_list_new(huge, &big) == ZY_COLL_OOM && big == NULL);
    ZyTuple *tuple = NULL;
    int x = 0;
    ZY_CHECK(zy_tuple_new(INT_TYPE, &x, SIZE_MAX / 2, &tuple) == ZY_COLL_OOM && tuple == NULL);
    ZyVector *vector = NULL;
    ZY_CHECK(zy_vector_new(INT_TYPE, &x, SIZE_MAX, &vector) == ZY_COLL_OOM && vector == NULL);
    ZY_CHECK(zy_test_live_blocks() == 0);
}

static void tuples_and_vectors(void) {
    int items[] = {1, 2, 3}, swapped[] = {2, 1, 3}, bad[] = {1, -1};
    ZyTuple *a = NULL, *b = NULL, *c = NULL, *empty = NULL, *u = NULL;
    ZY_CHECK(zy_tuple_new(INT_TYPE, items, 3, &a) == ZY_COLL_OK);
    ZY_CHECK(zy_tuple_new(INT_TYPE, items, 3, &b) == ZY_COLL_OK);
    ZY_CHECK(zy_tuple_new(INT_TYPE, swapped, 3, &c) == ZY_COLL_OK);
    ZY_CHECK(zy_tuple_new(INT_TYPE, NULL, 0, &empty) == ZY_COLL_OK);
    ZY_CHECK(zy_tuple_new(INT_TYPE, bad, 2, &u) == ZY_COLL_OK);
    ZY_CHECK(zy_tuple_length(a) == 3 && zy_tuple_length(empty) == 0);
    const void *p = NULL;
    ZY_CHECK(zy_tuple_get(a, 0, &p) == ZY_COLL_OK && *(const int *)p == 1);
    ZY_CHECK(zy_tuple_get(a, 3, &p) == ZY_COLL_INDEX);
    ZY_CHECK(zy_tuple_get(empty, 0, &p) == ZY_COLL_INDEX);
    bool same = false;
    ZY_CHECK(zy_tuple_equal(a, b, NULL, &same) == ZY_COLL_OK && same);
    ZY_CHECK(zy_tuple_equal(a, c, NULL, &same) == ZY_COLL_OK && !same);
    ZY_CHECK(zy_tuple_equal(a, empty, NULL, &same) == ZY_COLL_OK && !same);
    uint64_t ha = 0, hb = 0, hc = 0;
    ZY_CHECK(zy_tuple_hash(a, NULL, &ha) == ZY_COLL_OK && zy_tuple_hash(b, NULL, &hb) == ZY_COLL_OK);
    ZY_CHECK(zy_tuple_hash(c, NULL, &hc) == ZY_COLL_OK);
    ZY_CHECK(ha == hb && ha != hc);
    ZY_CHECK(zy_tuple_hash(u, NULL, &ha) == ZY_COLL_UNHASHABLE && ha == hb);
    ZyCollCursor cursor = {0};
    for (int i = 1; i <= 3; i++)
        ZY_CHECK(zy_tuple_next(a, &cursor, &p) == ZY_COLL_OK && *(const int *)p == i);
    ZY_CHECK(zy_tuple_next(a, &cursor, &p) == ZY_COLL_DONE);
    ZY_CHECK(zy_tuple_next(a, &cursor, &p) == ZY_COLL_DONE);
    ZyItemType plain = {sizeof(int), NULL, NULL};
    ZyTuple *q = NULL;
    ZY_CHECK(zy_tuple_new(plain, items, 3, &q) == ZY_COLL_OK);
    ZY_CHECK(zy_tuple_equal(q, q, NULL, &same) == ZY_COLL_BAD_ARGUMENT);
    ZY_CHECK(zy_tuple_hash(q, NULL, &ha) == ZY_COLL_UNHASHABLE);

    ZyVector *v = NULL, *none = NULL;
    ZY_CHECK(zy_vector_new(INT_TYPE, items, 3, &v) == ZY_COLL_OK);
    ZY_CHECK(zy_vector_new(INT_TYPE, NULL, 0, &none) == ZY_COLL_OK);
    ZY_CHECK(zy_vector_length(v) == 3 && zy_vector_length(none) == 0);
    ZY_CHECK(zy_vector_get(none, 0, &p) == ZY_COLL_INDEX);
    cursor = (ZyCollCursor){0};
    ZY_CHECK(zy_vector_next(v, &cursor, &p) == ZY_COLL_OK && *(const int *)p == 1);
    int x = 8;
    ZY_CHECK(zy_vector_set(v, 1, &x) == ZY_COLL_OK);
    ZY_CHECK(zy_vector_set(v, 3, &x) == ZY_COLL_INDEX);
    ZY_CHECK(zy_vector_next(v, &cursor, &p) == ZY_COLL_OK && *(const int *)p == 8);
    ZY_CHECK(zy_vector_set(v, 0, p) == ZY_COLL_OK);
    ZY_CHECK(zy_vector_get(v, 0, &p) == ZY_COLL_OK && *(const int *)p == 8);
    ZY_CHECK(zy_vector_set(v, 0, p) == ZY_COLL_OK);

    ZyTuple *t2 = NULL;
    ZyVector *v2 = NULL;
    zy_test_fail_after(0);
    ZY_CHECK(zy_tuple_new(INT_TYPE, items, 3, &t2) == ZY_COLL_OOM && t2 == NULL);
    ZY_CHECK(zy_vector_new(INT_TYPE, items, 3, &v2) == ZY_COLL_OOM && v2 == NULL);
    zy_test_fail_never();

    zy_tuple_free(a); zy_tuple_free(b); zy_tuple_free(c);
    zy_tuple_free(empty); zy_tuple_free(u); zy_tuple_free(q);
    zy_vector_free(v); zy_vector_free(none);
    zy_tuple_free(NULL); zy_vector_free(NULL);
    ZY_CHECK(zy_test_live_blocks() == 0);
}

static void null_arguments(void) {
    const void *p = NULL;
    int x = 0;
    ZY_CHECK(zy_list_new(INT_TYPE, NULL) == ZY_COLL_BAD_ARGUMENT);
    ZY_CHECK(zy_list_append(NULL, &x) == ZY_COLL_BAD_ARGUMENT);
    ZY_CHECK(zy_list_get(NULL, 0, &p) == ZY_COLL_BAD_ARGUMENT);
    ZY_CHECK(zy_tuple_new(INT_TYPE, NULL, 1, &(ZyTuple *){NULL}) == ZY_COLL_BAD_ARGUMENT);
    ZY_CHECK(zy_tuple_get(NULL, 0, &p) == ZY_COLL_BAD_ARGUMENT);
    ZY_CHECK(zy_vector_set(NULL, 0, &x) == ZY_COLL_BAD_ARGUMENT);
}

void test_sequences(void) {
    list_basics();
    list_aliasing();
    list_iteration();
    list_failures();
    tuples_and_vectors();
    null_arguments();
}
