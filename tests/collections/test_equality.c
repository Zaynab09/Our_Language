#include "tests.h"

static ZyList *list_of(ZyItemType type, const int *items, size_t count) {
    ZyList *list = NULL;
    ZY_CHECK(zy_list_new(type, &list) == ZY_COLL_OK);
    for (size_t i = 0; i < count; i++) ZY_CHECK(zy_list_append(list, &items[i]) == ZY_COLL_OK);
    return list;
}

static void sequences(void) {
    int items[] = {1, 2, 3}, other[] = {1, 2, 4};
    ZyList *a = list_of(INT_TYPE, items, 3), *b = list_of(INT_TYPE, items, 3);
    ZyList *c = list_of(INT_TYPE, other, 3), *d = list_of(INT_TYPE, items, 2);
    ZyList *empty = list_of(INT_TYPE, NULL, 0), *none = list_of(INT_TYPE, NULL, 0);
    bool same = false;
    ZY_CHECK(zy_list_equal(a, b, NULL, &same) == ZY_COLL_OK && same);
    ZY_CHECK(zy_list_equal(a, c, NULL, &same) == ZY_COLL_OK && !same);
    ZY_CHECK(zy_list_equal(empty, none, NULL, &same) == ZY_COLL_OK && same);
    ZY_CHECK(zy_list_equal(a, d, NULL, &same) == ZY_COLL_OK && !same);
    ZY_CHECK(zy_list_equal(a, a, NULL, &same) == ZY_COLL_OK && same);

    ZyVector *v = NULL, *w = NULL;
    ZY_CHECK(zy_vector_new(INT_TYPE, items, 3, &v) == ZY_COLL_OK);
    ZY_CHECK(zy_vector_new(INT_TYPE, items, 3, &w) == ZY_COLL_OK);
    ZY_CHECK(zy_vector_equal(v, w, NULL, &same) == ZY_COLL_OK && same);
    ZY_CHECK(zy_vector_set(w, 2, &other[2]) == ZY_COLL_OK);
    ZY_CHECK(zy_vector_equal(v, w, NULL, &same) == ZY_COLL_OK && !same);

    ZyItemType plain = {sizeof(int), NULL, NULL}, wider = {sizeof(long long), int_equal, int_hash};
    ZyList *p = list_of(plain, items, 3), *q = NULL;
    ZY_CHECK(zy_list_new(wider, &q) == ZY_COLL_OK);
    same = true;
    ZY_CHECK(zy_list_equal(a, p, NULL, &same) == ZY_COLL_BAD_ARGUMENT);
    ZY_CHECK(zy_list_equal(a, q, NULL, &same) == ZY_COLL_BAD_ARGUMENT);
    ZY_CHECK(zy_list_equal(a, NULL, NULL, &same) == ZY_COLL_BAD_ARGUMENT);
    ZY_CHECK(zy_vector_equal(NULL, v, NULL, &same) == ZY_COLL_BAD_ARGUMENT && same);
    ZyList *lists[] = {a, b, c, d, empty, none, p, q};
    for (size_t i = 0; i < sizeof lists / sizeof *lists; i++) zy_list_free(lists[i]);
    zy_vector_free(v);
    zy_vector_free(w);
}

static void tables(ZyItemType type) {
    ZyMap *a = NULL, *b = NULL;
    ZySet *s = NULL, *t = NULL;
    ZY_CHECK(zy_map_new(type, sizeof(int), &a) == ZY_COLL_OK);
    ZY_CHECK(zy_map_new(type, sizeof(int), &b) == ZY_COLL_OK);
    ZY_CHECK(zy_set_new(type, &s) == ZY_COLL_OK && zy_set_new(type, &t) == ZY_COLL_OK);
    bool same = false;
    ZY_CHECK(zy_map_equal(a, b, int_equal, NULL, &same) == ZY_COLL_OK && same);
    ZY_CHECK(zy_set_equal(s, t, NULL, &same) == ZY_COLL_OK && same);
    /* b gets the reverse order, and removed entries at both ends and inside. */
    for (int i = 0; i < 100; i++) {
        int back = 99 - i, extra = 1000 + i;
        ZY_CHECK(zy_map_set(a, &i, &extra) == ZY_COLL_OK);
        ZY_CHECK(zy_set_add(s, &i, NULL) == ZY_COLL_OK);
        ZY_CHECK(zy_map_set(b, &extra, &i) == ZY_COLL_OK);
        int value = 1000 + back;
        ZY_CHECK(zy_map_set(b, &back, &value) == ZY_COLL_OK);
        ZY_CHECK(zy_map_remove(b, &extra, NULL) == ZY_COLL_OK);
        ZY_CHECK(zy_set_add(t, &back, NULL) == ZY_COLL_OK);
    }
    ZY_CHECK(zy_map_equal(a, b, int_equal, NULL, &same) == ZY_COLL_OK && same);
    ZY_CHECK(zy_map_equal(b, a, int_equal, NULL, &same) == ZY_COLL_OK && same);
    ZY_CHECK(zy_set_equal(s, t, NULL, &same) == ZY_COLL_OK && same);
    int key = 50, value = 0, fresh = 500;
    ZY_CHECK(zy_map_set(b, &key, &value) == ZY_COLL_OK); /* same keys, one value differs */
    ZY_CHECK(zy_map_equal(a, b, int_equal, NULL, &same) == ZY_COLL_OK && !same);
    ZY_CHECK(zy_set_remove(t, &key) == ZY_COLL_OK);
    ZY_CHECK(zy_set_equal(s, t, NULL, &same) == ZY_COLL_OK && !same);
    ZY_CHECK(zy_set_add(t, &fresh, NULL) == ZY_COLL_OK); /* same length, one item differs */
    ZY_CHECK(zy_set_equal(s, t, NULL, &same) == ZY_COLL_OK && !same);
    ZY_CHECK(zy_set_equal(t, s, NULL, &same) == ZY_COLL_OK && !same);

    ZyMap *wide = NULL, *foreign = NULL;
    ZyItemType other = {sizeof(int), int_equal, type.hash == int_hash ? same_hash : int_hash};
    ZY_CHECK(zy_map_new(type, sizeof(long long), &wide) == ZY_COLL_OK);
    ZY_CHECK(zy_map_new(other, sizeof(int), &foreign) == ZY_COLL_OK);
    ZY_CHECK(zy_map_equal(a, wide, int_equal, NULL, &same) == ZY_COLL_BAD_ARGUMENT);
    ZY_CHECK(zy_map_equal(a, foreign, int_equal, NULL, &same) == ZY_COLL_BAD_ARGUMENT);
    ZY_CHECK(zy_map_equal(a, b, NULL, NULL, &same) == ZY_COLL_BAD_ARGUMENT);
    ZY_CHECK(zy_set_equal(s, NULL, NULL, &same) == ZY_COLL_BAD_ARGUMENT);
    zy_map_free(a);
    zy_map_free(b);
    zy_map_free(wide);
    zy_map_free(foreign);
    zy_set_free(s);
    zy_set_free(t);
}

/* Comparing with BROKEN or hashing it fails, like a fault in ZYRON code. */
enum { BROKEN = 13 };
static bool broken;
static ZyCollStatus faulty_equal(const void *a, const void *b, void *context, bool *out) {
    if (broken && (*(const int *)a == BROKEN || *(const int *)b == BROKEN)) return ZY_COLL_ERROR;
    return int_equal(a, b, context, out);
}
static ZyCollStatus faulty_hash(const void *item, void *context, uint64_t *out) {
    if (broken && *(const int *)item == BROKEN + 1) return ZY_COLL_OOM;
    return same_hash(item, context, out);
}

static void callback_failures(void) {
    ZyItemType type = {sizeof(int), faulty_equal, faulty_hash};
    int items[] = {1, BROKEN, 2}, two = 2, bad = BROKEN + 1, one = 1, value = 7;
    ZyList *list = list_of(type, items, 3), *twin = list_of(type, items, 3);
    ZyTuple *tuple = NULL;
    ZY_CHECK(zy_tuple_new(type, &bad, 1, &tuple) == ZY_COLL_OK);
    ZyMap *map = NULL, *copy = NULL;
    ZySet *set = NULL, *peer = NULL;
    ZY_CHECK(zy_map_new(type, sizeof(int), &map) == ZY_COLL_OK);
    ZY_CHECK(zy_map_new(type, sizeof(int), &copy) == ZY_COLL_OK);
    ZY_CHECK(zy_set_new(type, &set) == ZY_COLL_OK && zy_set_new(type, &peer) == ZY_COLL_OK);
    for (int i = 0; i < 2; i++) { /* BROKEN comes first on every probe path */
        int key = i == 0 ? BROKEN : 1;
        ZY_CHECK(zy_map_set(map, &key, &key) == ZY_COLL_OK && zy_map_set(copy, &key, &key) == ZY_COLL_OK);
        ZY_CHECK(zy_set_add(set, &key, NULL) == ZY_COLL_OK && zy_set_add(peer, &key, NULL) == ZY_COLL_OK);
    }
    broken = true;
    bool flag = true;
    const void *p = &value;
    uint64_t hash = 5;
    ZY_CHECK(zy_list_contains(list, &one, &flag) == ZY_COLL_OK && flag); /* found before the fault */
    ZY_CHECK(zy_list_contains(list, &two, &flag) == ZY_COLL_ERROR);
    ZY_CHECK(zy_list_equal(list, twin, NULL, &flag) == ZY_COLL_ERROR);
    ZY_CHECK(zy_tuple_hash(tuple, NULL, &hash) == ZY_COLL_OOM && hash == 5);
    ZY_CHECK(zy_map_get(map, &one, &p) == ZY_COLL_ERROR && p == &value);
    ZY_CHECK(zy_map_get(map, &bad, &p) == ZY_COLL_OOM);
    ZY_CHECK(zy_map_contains(map, &two, &flag) == ZY_COLL_ERROR);
    ZY_CHECK(zy_map_set(map, &two, &value) == ZY_COLL_ERROR);
    ZY_CHECK(zy_map_set(map, &one, &value) == ZY_COLL_ERROR);
    ZY_CHECK(zy_map_remove(map, &one, NULL) == ZY_COLL_ERROR);
    ZY_CHECK(zy_map_equal(map, copy, int_equal, NULL, &flag) == ZY_COLL_ERROR);
    ZY_CHECK(zy_set_add(set, &two, &flag) == ZY_COLL_ERROR);
    ZY_CHECK(zy_set_contains(set, &one, &flag) == ZY_COLL_ERROR);
    ZY_CHECK(zy_set_remove(set, &one) == ZY_COLL_ERROR);
    ZY_CHECK(zy_set_equal(set, peer, NULL, &flag) == ZY_COLL_ERROR && flag);
    broken = false;
    ZY_CHECK(zy_map_length(map) == 2 && zy_set_length(set) == 2); /* nothing changed */
    ZY_CHECK(zy_map_equal(map, copy, int_equal, NULL, &flag) == ZY_COLL_OK && flag);
    int same_keys = BROKEN;
    ZY_CHECK(zy_map_get(map, &same_keys, &p) == ZY_COLL_OK && *(const int *)p == BROKEN);
    broken = true; /* a fault in the values only */
    ZyMap *x = NULL, *y = NULL;
    ZY_CHECK(zy_map_new(INT_TYPE, sizeof(int), &x) == ZY_COLL_OK);
    ZY_CHECK(zy_map_new(INT_TYPE, sizeof(int), &y) == ZY_COLL_OK);
    ZY_CHECK(zy_map_set(x, &one, &items[1]) == ZY_COLL_OK && zy_map_set(y, &one, &items[1]) == ZY_COLL_OK);
    ZY_CHECK(zy_map_equal(x, y, faulty_equal, NULL, &flag) == ZY_COLL_ERROR);
    broken = false;
    zy_list_free(list);
    zy_list_free(twin);
    zy_tuple_free(tuple);
    zy_map_free(map);
    zy_map_free(copy);
    zy_map_free(x);
    zy_map_free(y);
    zy_set_free(set);
    zy_set_free(peer);
}

/* A small stand-in for ZyValue: a number, or a nested list. */
typedef struct { int number; ZyList *list; } Node;
static ZyCollStatus node_equal(const void *a, const void *b, void *context, bool *out) {
    const Node *x = a, *y = b;
    if (x->list == NULL || y->list == NULL) {
        *out = x->list == y->list && x->number == y->number;
        return ZY_COLL_OK;
    }
    int *depth = context;
    if (*depth == 0) return ZY_COLL_ERROR;
    --*depth;
    ZyCollStatus status = zy_list_equal(x->list, y->list, context, out);
    ++*depth;
    return status;
}

static void nested(void) {
    ZyItemType type = {sizeof(Node), node_equal, NULL};
    ZyList *inner[2] = {NULL, NULL}, *outer[2] = {NULL, NULL};
    for (int i = 0; i < 2; i++) {
        ZY_CHECK(zy_list_new(type, &inner[i]) == ZY_COLL_OK && zy_list_new(type, &outer[i]) == ZY_COLL_OK);
        Node number = {5, NULL}, child = {0, inner[i]};
        ZY_CHECK(zy_list_append(inner[i], &number) == ZY_COLL_OK);
        ZY_CHECK(zy_list_append(outer[i], &child) == ZY_COLL_OK);
    }
    int depth = 100;
    bool same = false;
    ZY_CHECK(zy_list_equal(outer[0], outer[1], &depth, &same) == ZY_COLL_OK && same && depth == 100);
    Node six = {6, NULL};
    ZY_CHECK(zy_list_set(inner[1], 0, &six) == ZY_COLL_OK);
    ZY_CHECK(zy_list_equal(outer[0], outer[1], &depth, &same) == ZY_COLL_OK && !same);
    /* Each list now holds itself: the limit turns endless recursion into ERROR. */
    for (int i = 0; i < 2; i++) {
        Node self = {0, outer[i]};
        ZY_CHECK(zy_list_set(outer[i], 0, &self) == ZY_COLL_OK);
    }
    ZY_CHECK(zy_list_equal(outer[0], outer[1], &depth, &same) == ZY_COLL_ERROR && depth == 100);
    ZY_CHECK(zy_list_equal(outer[0], outer[0], &depth, &same) == ZY_COLL_ERROR);
    for (int i = 0; i < 2; i++) {
        zy_list_free(inner[i]);
        zy_list_free(outer[i]);
    }
}

/* Map keys that are tuples: the item is a ZyTuple pointer. */
static ZyCollStatus tuple_equal(const void *a, const void *b, void *context, bool *out) {
    return zy_tuple_equal(*(ZyTuple *const *)a, *(ZyTuple *const *)b, context, out);
}
static ZyCollStatus tuple_hash(const void *item, void *context, uint64_t *out) {
    return zy_tuple_hash(*(ZyTuple *const *)item, context, out);
}
static ZyTuple *pair_of(ZyItemType type, int first, int second) {
    ZyTuple *tuple = NULL;
    ZY_CHECK(zy_tuple_new(type, (int[]){first, second}, 2, &tuple) == ZY_COLL_OK);
    return tuple;
}

/* A key is found through any equal tuple, not only through the stored one. */
static void tuple_keys(ZyItemType type) {
    enum { COUNT = 40 };
    ZyItemType key_type = {sizeof(ZyTuple *), tuple_equal, tuple_hash};
    ZyItemType foreign_type = {sizeof(int), int_equal,
                               type.hash == int_hash ? same_hash : int_hash};
    ZyTuple *keys[COUNT];
    ZyMap *map = NULL;
    ZY_CHECK(zy_map_new(key_type, sizeof(int), &map) == ZY_COLL_OK);
    for (int i = 0; i < COUNT; i++) {
        keys[i] = pair_of(type, i, i + 1);
        ZY_CHECK(zy_map_set(map, &keys[i], &i) == ZY_COLL_OK);
    }
    for (int i = 0; i < COUNT; i++) {
        ZyTuple *twin = pair_of(type, i, i + 1), *swapped = pair_of(type, i + 1, i);
        ZyTuple *foreign = pair_of(foreign_type, i, i + 1); /* same numbers, other hash */
        uint64_t hash = 0, twin_hash = 1;
        bool same = false;
        const void *value = NULL, *key = NULL;
        int changed = 100 + i, removed = 0;
        ZY_CHECK(zy_tuple_equal(keys[i], twin, NULL, &same) == ZY_COLL_OK && same);
        ZY_CHECK(zy_tuple_hash(keys[i], NULL, &hash) == ZY_COLL_OK);
        ZY_CHECK(zy_tuple_hash(twin, NULL, &twin_hash) == ZY_COLL_OK && hash == twin_hash);
        ZY_CHECK(zy_tuple_equal(keys[i], foreign, NULL, &same) == ZY_COLL_BAD_ARGUMENT);
        ZY_CHECK(zy_map_get(map, &swapped, &value) == ZY_COLL_NO_KEY);
        ZY_CHECK(zy_map_get(map, &twin, &value) == ZY_COLL_OK && *(const int *)value == i);
        ZY_CHECK(zy_map_set(map, &twin, &changed) == ZY_COLL_OK);
        ZY_CHECK(zy_map_length(map) == (size_t)(COUNT - i)); /* replaced, not added */
        ZyCollCursor cursor = {0};
        ZY_CHECK(zy_map_next(map, &cursor, &key, &value) == ZY_COLL_OK);
        ZY_CHECK(*(ZyTuple *const *)key == keys[i] && *(const int *)value == changed);
        ZY_CHECK(zy_map_remove(map, &twin, &removed) == ZY_COLL_OK && removed == changed);
        ZY_CHECK(zy_map_get(map, &keys[i], &value) == ZY_COLL_NO_KEY);
        zy_tuple_free(twin);
        zy_tuple_free(swapped);
        zy_tuple_free(foreign);
    }
    ZY_CHECK(zy_map_length(map) == 0);
    for (int i = 0; i < COUNT; i++) zy_tuple_free(keys[i]);
    zy_map_free(map);
}

/* Item types that hash or compare differently must not give equal containers:
 * equal tuples would then have different hashes. */
static void foreign_items(void) {
    static const int items[] = {1, 2};
    const ZyItemType others[] = {
        COLLIDING, {sizeof(int), int_equal, NULL}, {sizeof(int), faulty_equal, int_hash}};
    for (size_t i = 0; i < sizeof others / sizeof *others; i++) {
        ZyTuple *t = pair_of(INT_TYPE, 1, 2), *u = pair_of(others[i], 1, 2);
        ZyList *a = list_of(INT_TYPE, items, 2), *b = list_of(others[i], items, 2);
        ZyVector *v = NULL, *w = NULL;
        ZY_CHECK(zy_vector_new(INT_TYPE, items, 2, &v) == ZY_COLL_OK);
        ZY_CHECK(zy_vector_new(others[i], items, 2, &w) == ZY_COLL_OK);
        bool same = false;
        ZY_CHECK(zy_tuple_equal(t, u, NULL, &same) == ZY_COLL_BAD_ARGUMENT && !same);
        ZY_CHECK(zy_tuple_equal(u, t, NULL, &same) == ZY_COLL_BAD_ARGUMENT && !same);
        ZY_CHECK(zy_list_equal(a, b, NULL, &same) == ZY_COLL_BAD_ARGUMENT && !same);
        ZY_CHECK(zy_vector_equal(v, w, NULL, &same) == ZY_COLL_BAD_ARGUMENT && !same);
        zy_tuple_free(t);
        zy_tuple_free(u);
        zy_list_free(a);
        zy_list_free(b);
        zy_vector_free(v);
        zy_vector_free(w);
    }
}

void test_equality(void) {
    sequences();
    tables(INT_TYPE);
    tables(COLLIDING);
    callback_failures();
    nested();
    tuple_keys(INT_TYPE);
    tuple_keys(COLLIDING);
    foreign_items();
    ZY_CHECK(zy_test_live_blocks() == 0);
}
