#include "tests.h"

#include <time.h>

#ifdef __SANITIZE_ADDRESS__
/* From the ASan runtime; its header is not shipped in the gcc image. */
size_t __sanitizer_get_current_allocated_bytes(void);
#endif

static ZyCollStatus str_equal(const void *a, const void *b, void *context, bool *out) {
    (void)context;
    *out = strcmp(*(const char *const *)a, *(const char *const *)b) == 0;
    return ZY_COLL_OK;
}
static ZyCollStatus str_hash(const void *item, void *context, uint64_t *out) {
    (void)context;
    uint64_t h = 1469598103934665603u;
    for (const char *s = *(const char *const *)item; *s != '\0'; s++)
        h = (h ^ (unsigned char)*s) * 1099511628211u;
    *out = h;
    return ZY_COLL_OK;
}

static ZyMap *int_map(ZyItemType type) {
    ZyMap *map = NULL;
    ZY_CHECK(zy_map_new(type, sizeof(int), &map) == ZY_COLL_OK);
    return map;
}

static void put(ZyMap *map, int key, int value) {
    ZY_CHECK(zy_map_set(map, &key, &value) == ZY_COLL_OK);
}

static int fetch(const ZyMap *map, int key) {
    const void *p = NULL;
    ZY_CHECK(zy_map_get(map, &key, &p) == ZY_COLL_OK);
    return *(const int *)p;
}

/* The map holds exactly these pairs, in this order. */
static void expect_map(const ZyMap *map, const int *keys, const int *values, size_t count) {
    ZY_CHECK(zy_map_length(map) == count);
    ZyCollCursor cursor = {0};
    const void *k = NULL, *v = NULL;
    for (size_t i = 0; i < count; i++) {
        ZY_CHECK(zy_map_next(map, &cursor, &k, &v) == ZY_COLL_OK);
        ZY_CHECK(*(const int *)k == keys[i] && *(const int *)v == values[i]);
        ZY_CHECK(fetch(map, keys[i]) == values[i]);
    }
    ZY_CHECK(zy_map_next(map, &cursor, &k, &v) == ZY_COLL_DONE);
    ZY_CHECK(zy_map_next(map, &cursor, NULL, NULL) == ZY_COLL_DONE);
}

static void strings(void) {
    ZyItemType type = {sizeof(char *), str_equal, str_hash};
    ZyMap *map = NULL;
    ZY_CHECK(zy_map_new(type, sizeof(int), &map) == ZY_COLL_OK);
    const char *name = "name", *age = "age", *city = "city";
    char copy[] = "name";
    const char *other = copy;
    const void *p = NULL;
    ZY_CHECK(zy_map_get(map, &name, &p) == ZY_COLL_NO_KEY && p == NULL);
    ZY_CHECK(zy_map_remove(map, &name, NULL) == ZY_COLL_NO_KEY);
    ZyCollCursor cursor = {0};
    ZY_CHECK(zy_map_next(map, &cursor, NULL, NULL) == ZY_COLL_DONE);
    int one = 1, two = 2, three = 3;
    ZY_CHECK(zy_map_set(map, &name, &one) == ZY_COLL_OK);
    ZY_CHECK(zy_map_set(map, &age, &two) == ZY_COLL_OK);
    ZY_CHECK(zy_map_set(map, &other, &three) == ZY_COLL_OK);
    ZY_CHECK(zy_map_length(map) == 2);
    cursor = (ZyCollCursor){0};
    const void *k = NULL, *v = NULL;
    ZY_CHECK(zy_map_next(map, &cursor, &k, &v) == ZY_COLL_OK);
    ZY_CHECK(*(const char *const *)k == name && *(const int *)v == 3); /* first key kept */
    ZY_CHECK(zy_map_next(map, &cursor, &k, &v) == ZY_COLL_OK);
    ZY_CHECK(*(const char *const *)k == age && *(const int *)v == 2);
    bool has = true;
    ZY_CHECK(zy_map_contains(map, &city, &has) == ZY_COLL_OK && !has);
    int removed = 0;
    ZY_CHECK(zy_map_remove(map, &other, &removed) == ZY_COLL_OK && removed == 3);
    ZY_CHECK(zy_map_length(map) == 1);
    zy_map_free(map);
    zy_map_free(NULL);
    ZY_CHECK(zy_test_live_blocks() == 0);
}

static void collisions(ZyItemType type) {
    enum { N = 500 };
    ZyMap *map = int_map(type);
    for (int i = 0; i < N; i++) put(map, i, i * 3);
    for (int i = 0; i < N; i++) ZY_CHECK(fetch(map, i) == i * 3);
    int missing = N + 1;
    const void *p = NULL;
    ZY_CHECK(zy_map_get(map, &missing, &p) == ZY_COLL_NO_KEY);
    for (int i = 0; i < N; i += 2)
        ZY_CHECK(zy_map_remove(map, &i, NULL) == ZY_COLL_OK);
    for (int i = 0; i < N; i++) {
        bool has = false;
        ZY_CHECK(zy_map_contains(map, &i, &has) == ZY_COLL_OK && has == (i % 2 == 1));
    }
    for (int i = 0; i < N; i += 2) put(map, i, -i);
    ZyCollCursor cursor = {0};
    const void *k = NULL;
    for (int i = 0; i < N; i++) {
        ZY_CHECK(zy_map_next(map, &cursor, &k, NULL) == ZY_COLL_OK);
        ZY_CHECK(*(const int *)k == (i < N / 2 ? 2 * i + 1 : 2 * (i - N / 2)));
    }
    for (int i = 0; i < N; i++)
        ZY_CHECK(zy_map_remove(map, &i, NULL) == ZY_COLL_OK);
    ZY_CHECK(zy_map_length(map) == 0);
    ZY_CHECK(zy_map_get(map, &missing, &p) == ZY_COLL_NO_KEY);
    zy_map_free(map);
    ZY_CHECK(zy_test_live_blocks() == 0);
}

static void unhashable_and_bad(void) {
    ZyMap *map = int_map(INT_TYPE);
    int key = -1, value = 1, removed = 77;
    const void *p = NULL;
    bool has = true;
    ZY_CHECK(zy_map_get(map, &key, &p) == ZY_COLL_UNHASHABLE && p == NULL);
    ZY_CHECK(zy_map_set(map, &key, &value) == ZY_COLL_UNHASHABLE);
    ZY_CHECK(zy_map_contains(map, &key, &has) == ZY_COLL_UNHASHABLE && has);
    ZY_CHECK(zy_map_remove(map, &key, &removed) == ZY_COLL_UNHASHABLE && removed == 77);
    ZY_CHECK(zy_map_length(map) == 0);
    ZY_CHECK(zy_map_set(map, NULL, &value) == ZY_COLL_BAD_ARGUMENT);
    ZY_CHECK(zy_map_set(map, &value, NULL) == ZY_COLL_BAD_ARGUMENT);
    zy_map_free(map);

    ZyItemType no_hash = {sizeof(int), int_equal, NULL}, no_equal = {sizeof(int), NULL, int_hash};
    ZyMap *bad = NULL;
    ZySet *set = NULL;
    ZY_CHECK(zy_map_new(no_hash, sizeof(int), &bad) == ZY_COLL_BAD_ARGUMENT && bad == NULL);
    ZY_CHECK(zy_map_new(no_equal, sizeof(int), &bad) == ZY_COLL_BAD_ARGUMENT);
    ZY_CHECK(zy_map_new(INT_TYPE, 0, &bad) == ZY_COLL_BAD_ARGUMENT);
    ZY_CHECK(zy_map_new(INT_TYPE, SIZE_MAX, &bad) == ZY_COLL_OOM && bad == NULL);
    ZY_CHECK(zy_set_new(no_hash, &set) == ZY_COLL_BAD_ARGUMENT && set == NULL);
    ZY_CHECK(zy_test_live_blocks() == 0);
}

static void aliasing(void) {
    ZyMap *map = int_map(INT_TYPE);
    put(map, 1, 100);
    for (int i = 0; i < 300; i++) {
        /* A stored value becomes a new key: covers the rebuilds. */
        const void *value = NULL;
        int last = i == 0 ? 1 : 99 + i;
        ZY_CHECK(zy_map_get(map, &last, &value) == ZY_COLL_OK);
        int next = *(const int *)value + 1;
        ZY_CHECK(zy_map_set(map, value, &next) == ZY_COLL_OK);
        ZY_CHECK(fetch(map, next - 1) == next);
    }
    const void *k = NULL, *v = NULL;
    ZyCollCursor cursor = {0};
    ZY_CHECK(zy_map_next(map, &cursor, &k, &v) == ZY_COLL_OK);
    ZY_CHECK(zy_map_set(map, k, v) == ZY_COLL_OK && fetch(map, 1) == 100);
    /* Removing by a borrowed key, including the removals that shrink. */
    while (zy_map_length(map) > 0) {
        cursor = (ZyCollCursor){0};
        ZY_CHECK(zy_map_next(map, &cursor, &k, NULL) == ZY_COLL_OK);
        ZY_CHECK(zy_map_remove(map, k, NULL) == ZY_COLL_OK);
    }
    zy_map_free(map);
    ZY_CHECK(zy_test_live_blocks() == 0);
}

static void iteration(void) {
    ZyMap *map = int_map(INT_TYPE);
    for (int i = 0; i < 3; i++) put(map, i, i);
    ZyCollCursor a = {0}, b = {0};
    const void *k = NULL;
    ZY_CHECK(zy_map_next(map, &a, &k, NULL) == ZY_COLL_OK && *(const int *)k == 0);
    ZY_CHECK(zy_map_next(map, &b, &k, NULL) == ZY_COLL_OK && *(const int *)k == 0);
    ZY_CHECK(zy_map_next(map, &a, &k, NULL) == ZY_COLL_OK && *(const int *)k == 1);
    put(map, 1, 50); /* replacing is not a change */
    ZY_CHECK(zy_map_next(map, &b, &k, NULL) == ZY_COLL_OK && *(const int *)k == 1);
    ZY_CHECK(zy_map_next(map, &a, &k, NULL) == ZY_COLL_OK && *(const int *)k == 2);
    ZY_CHECK(zy_map_next(map, &a, &k, NULL) == ZY_COLL_DONE);
    put(map, 3, 3);
    ZY_CHECK(zy_map_next(map, &b, &k, NULL) == ZY_COLL_CHANGED);
    ZY_CHECK(zy_map_next(map, &b, &k, NULL) == ZY_COLL_CHANGED);
    ZyCollCursor c = {0};
    ZY_CHECK(zy_map_next(map, &c, &k, NULL) == ZY_COLL_OK);
    int zero = 0;
    ZY_CHECK(zy_map_remove(map, &zero, NULL) == ZY_COLL_OK);
    ZY_CHECK(zy_map_next(map, &c, &k, NULL) == ZY_COLL_CHANGED);
    expect_map(map, (int[]){1, 2, 3}, (int[]){50, 2, 3}, 3);
    put(map, 0, 4); /* re-inserted keys go to the end */
    expect_map(map, (int[]){1, 2, 3, 0}, (int[]){50, 2, 3, 4}, 4);
    zy_map_free(map);
    ZY_CHECK(zy_test_live_blocks() == 0);
}

static void sets(void) {
    ZySet *set = NULL;
    ZY_CHECK(zy_set_new(INT_TYPE, &set) == ZY_COLL_OK);
    int x = 5;
    bool added = false, has = true;
    ZY_CHECK(zy_set_contains(set, &x, &has) == ZY_COLL_OK && !has);
    ZY_CHECK(zy_set_remove(set, &x) == ZY_COLL_NO_KEY);
    ZY_CHECK(zy_set_add(set, &x, &added) == ZY_COLL_OK && added);
    ZY_CHECK(zy_set_add(set, &x, &added) == ZY_COLL_OK && !added);
    ZY_CHECK(zy_set_add(set, &x, NULL) == ZY_COLL_OK);
    for (int i = 0; i < 1000; i++) ZY_CHECK(zy_set_add(set, &i, NULL) == ZY_COLL_OK);
    ZY_CHECK(zy_set_length(set) == 1000);
    ZyCollCursor cursor = {0};
    const void *p = NULL;
    ZY_CHECK(zy_set_next(set, &cursor, &p) == ZY_COLL_OK && *(const int *)p == 5);
    ZY_CHECK(zy_set_add(set, p, &added) == ZY_COLL_OK && !added);
    ZY_CHECK(zy_set_next(set, &cursor, &p) == ZY_COLL_OK && *(const int *)p == 0);
    ZY_CHECK(zy_set_remove(set, p) == ZY_COLL_OK);
    ZY_CHECK(zy_set_next(set, &cursor, &p) == ZY_COLL_CHANGED);
    x = -3;
    added = true;
    ZY_CHECK(zy_set_add(set, &x, &added) == ZY_COLL_UNHASHABLE && added);
    zy_set_free(set);
    zy_set_free(NULL);
    ZY_CHECK(zy_test_live_blocks() == 0);
}

/* Items larger than one max_align_t unit must stay aligned. */
typedef struct { long double a; char c; } Wide;
static ZyCollStatus wide_equal(const void *a, const void *b, void *context, bool *out) {
    (void)context;
    *out = ((const Wide *)a)->c == ((const Wide *)b)->c;
    return ZY_COLL_OK;
}
static ZyCollStatus wide_hash(const void *item, void *context, uint64_t *out) {
    (void)context;
    *out = (unsigned char)((const Wide *)item)->c;
    return ZY_COLL_OK;
}

static ZyCollStatus byte_equal(const void *a, const void *b, void *context, bool *out) {
    (void)context;
    *out = *(const unsigned char *)a == *(const unsigned char *)b;
    return ZY_COLL_OK;
}
static ZyCollStatus byte_hash(const void *item, void *context, uint64_t *out) {
    (void)context;
    *out = *(const unsigned char *)item;
    return ZY_COLL_OK;
}

static void alignment(void) {
    ZyItemType type = {sizeof(Wide), wide_equal, wide_hash};
    ZyMap *map = NULL;
    ZY_CHECK(zy_map_new(type, sizeof(Wide), &map) == ZY_COLL_OK);
    /* A one-byte key must not leave the value misaligned. */
    ZyMap *small = NULL;
    ZyItemType bytes = {1, byte_equal, byte_hash};
    ZY_CHECK(zy_map_new(bytes, sizeof(long double), &small) == ZY_COLL_OK);
    for (int i = 0; i < 20; i++) {
        unsigned char key = (unsigned char)i;
        long double value = (long double)i;
        const void *stored = NULL;
        ZY_CHECK(zy_map_set(small, &key, &value) == ZY_COLL_OK);
        ZY_CHECK(zy_map_get(small, &key, &stored) == ZY_COLL_OK);
        ZY_CHECK((uintptr_t)stored % _Alignof(long double) == 0);
        ZY_CHECK(*(const long double *)stored == value);
    }
    zy_map_free(small);
    for (int i = 0; i < 100; i++) {
        Wide w = {(long double)i, (char)i};
        ZY_CHECK(zy_map_set(map, &w, &w) == ZY_COLL_OK);
    }
    ZyCollCursor cursor = {0};
    const void *k = NULL, *v = NULL;
    for (int i = 0; i < 100; i++) {
        ZY_CHECK(zy_map_next(map, &cursor, &k, &v) == ZY_COLL_OK);
        ZY_CHECK((uintptr_t)k % _Alignof(Wide) == 0 && (uintptr_t)v % _Alignof(Wide) == 0);
        ZY_CHECK(((const Wide *)v)->a == (long double)i);
    }
    zy_map_free(map);
    ZY_CHECK(zy_test_live_blocks() == 0);
}

static size_t heap_bytes(void) {
#ifdef __SANITIZE_ADDRESS__
    return __sanitizer_get_current_allocated_bytes();
#else
    return 0;
#endif
}

static void churn(ZyItemType type, int live, int rounds) {
    size_t before = heap_bytes();
    ZyMap *map = int_map(type);
    for (int i = 0; i < rounds; i++) {
        put(map, i, i);
        if (i >= live) {
            int old = i - live;
            ZY_CHECK(zy_map_remove(map, &old, NULL) == ZY_COLL_OK);
            ZY_CHECK(zy_map_remove(map, &old, NULL) == ZY_COLL_NO_KEY);
        }
    }
    ZY_CHECK(zy_map_length(map) == (size_t)live);
    ZY_CHECK(heap_bytes() - before < 4096 + (size_t)live * 800);
    /* A table that was large gives the memory back. */
    for (int i = 0; i < 20000 && type.hash == int_hash; i++) put(map, rounds + i, i);
    for (int i = 0; i < 20000 && type.hash == int_hash; i++) {
        int key = rounds + i;
        ZY_CHECK(zy_map_remove(map, &key, NULL) == ZY_COLL_OK);
    }
    ZY_CHECK(heap_bytes() - before < 4096 + (size_t)live * 800);
    for (int i = rounds - live; i < rounds; i++) ZY_CHECK(fetch(map, i) == i);
    zy_map_free(map);
    ZY_CHECK(zy_test_live_blocks() == 0);
}

/* The two patterns below were quadratic. Call counts cannot show that (probing
 * dead slots calls nothing), so they are timed: the quadratic code needs far
 * more than the limit, the linear code a small fraction of it. */
enum { BIG = 128000 };
#define TIME_LIMIT 3.0

static void check_time(clock_t start, int step) {
    if (step % 1024 == 0)
        ZY_CHECK((double)(clock() - start) / CLOCKS_PER_SEC < TIME_LIMIT);
}

/* Keys 0..BIG-1 without `moved`, then `moved` last. */
static int toggled_key(int i, int moved) {
    return i == BIG - 1 ? moved : i < moved ? i : i + 1;
}

static void toggle_one_key(void) {
    ZyMap *map = int_map(INT_TYPE);
    ZySet *set = NULL;
    ZY_CHECK(zy_set_new(INT_TYPE, &set) == ZY_COLL_OK);
    for (int i = 0; i < BIG; i++) {
        put(map, i, i);
        ZY_CHECK(zy_set_add(set, &i, NULL) == ZY_COLL_OK);
    }
    int moved = BIG / 2;
    clock_t start = clock();
    for (int i = 0; i < BIG; i++) {
        ZY_CHECK(zy_map_remove(map, &moved, NULL) == ZY_COLL_OK);
        put(map, moved, moved);
        check_time(start, i);
    }
    start = clock();
    for (int i = 0; i < BIG; i++) {
        bool added = false;
        ZY_CHECK(zy_set_remove(set, &moved) == ZY_COLL_OK);
        ZY_CHECK(zy_set_add(set, &moved, &added) == ZY_COLL_OK && added);
        check_time(start, i);
    }
    ZY_CHECK(zy_map_length(map) == BIG && zy_set_length(set) == BIG);
    ZyCollCursor a = {0}, b = {0};
    const void *k = NULL, *v = NULL, *item = NULL;
    for (int i = 0; i < BIG; i++) {
        int want = toggled_key(i, moved);
        ZY_CHECK(zy_map_next(map, &a, &k, &v) == ZY_COLL_OK);
        ZY_CHECK(*(const int *)k == want && *(const int *)v == want);
        ZY_CHECK(zy_set_next(set, &b, &item) == ZY_COLL_OK && *(const int *)item == want);
        ZY_CHECK(fetch(map, want) == want);
    }
    ZY_CHECK(zy_map_next(map, &a, NULL, NULL) == ZY_COLL_DONE);
    ZY_CHECK(zy_set_next(set, &b, &item) == ZY_COLL_DONE);
    zy_map_free(map);
    zy_set_free(set);
    ZY_CHECK(zy_test_live_blocks() == 0);
}

static void drain_from_front(void) {
    ZyMap *map = int_map(INT_TYPE);
    ZySet *set = NULL;
    ZY_CHECK(zy_set_new(INT_TYPE, &set) == ZY_COLL_OK);
    for (int i = 0; i < BIG; i++) {
        put(map, i, -i);
        ZY_CHECK(zy_set_add(set, &i, NULL) == ZY_COLL_OK);
    }
    clock_t start = clock();
    for (int i = 0; i < BIG; i++) {
        ZyCollCursor cursor = {0};
        const void *k = NULL, *v = NULL;
        ZY_CHECK(zy_map_next(map, &cursor, &k, &v) == ZY_COLL_OK);
        ZY_CHECK(*(const int *)k == i && *(const int *)v == -i);
        ZY_CHECK(zy_map_remove(map, k, NULL) == ZY_COLL_OK);
        check_time(start, i);
    }
    start = clock();
    for (int i = 0; i < BIG; i++) {
        ZyCollCursor cursor = {0};
        const void *item = NULL;
        ZY_CHECK(zy_set_next(set, &cursor, &item) == ZY_COLL_OK && *(const int *)item == i);
        ZY_CHECK(zy_set_remove(set, item) == ZY_COLL_OK);
        check_time(start, i);
    }
    ZY_CHECK(zy_map_length(map) == 0 && zy_set_length(set) == 0);
    /* An emptied table takes new items again. */
    put(map, 5, 6);
    expect_map(map, (int[]){5}, (int[]){6}, 1);
    zy_map_free(map);
    zy_set_free(set);
    ZY_CHECK(zy_test_live_blocks() == 0);
}

static uint32_t seed = 12345;
static int random_below(int n) {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return (int)(seed % (uint32_t)n);
}

/* Random operations, some with failing allocation, against an ordered array. */
static void randomized(void) {
    enum { RANGE = 200 };
    int keys[RANGE], values[RANGE];
    size_t count = 0;
    ZyMap *map = int_map(INT_TYPE);
    for (int step = 0; step < 100000; step++) {
        /* Phases that fill and then drain the map. */
        int set_percent = (step / 5000) % 2 == 0 ? 70 : 25;
        int key = random_below(RANGE), value = random_below(1000000);
        size_t at = 0;
        while (at < count && keys[at] != key) at++;
        bool fail = random_below(4) == 0;
        if (fail) zy_test_fail_after((size_t)random_below(2));
        if (random_below(100) < set_percent) {
            ZyCollStatus status = zy_map_set(map, &key, &value);
            zy_test_fail_never();
            if (status == ZY_COLL_OK) {
                if (at == count) keys[count++] = key;
                values[at] = value;
            } else {
                ZY_CHECK(status == ZY_COLL_OOM && fail && at == count);
            }
        } else {
            int removed = -1;
            ZyCollStatus status = zy_map_remove(map, &key, &removed);
            zy_test_fail_never();
            if (at == count) {
                ZY_CHECK(status == ZY_COLL_NO_KEY && removed == -1);
            } else {
                ZY_CHECK(status == ZY_COLL_OK && removed == values[at]);
                memmove(keys + at, keys + at + 1, (count - at - 1) * sizeof *keys);
                memmove(values + at, values + at + 1, (count - at - 1) * sizeof *values);
                count--;
            }
        }
        ZY_CHECK(zy_map_length(map) == count);
        if (step % 97 == 0) expect_map(map, keys, values, count);
    }
    expect_map(map, keys, values, count);
    zy_map_free(map);
    ZY_CHECK(zy_test_live_blocks() == 0);
}

static void failures(void) {
    for (size_t n = 0;; n++) {
        ZyMap *map = (ZyMap *)&n;
        ZySet *set = (ZySet *)&n;
        zy_test_fail_after(n);
        ZyCollStatus a = zy_map_new(INT_TYPE, sizeof(int), &map);
        ZyCollStatus b = zy_set_new(INT_TYPE, &set);
        zy_test_fail_never();
        ZY_CHECK(a == ZY_COLL_OK ? map != NULL : a == ZY_COLL_OOM && map == NULL);
        ZY_CHECK(b == ZY_COLL_OK ? set != NULL : b == ZY_COLL_OOM && set == NULL);
        zy_map_free(map);
        zy_set_free(set);
        ZY_CHECK(zy_test_live_blocks() == 0);
        if (a == ZY_COLL_OK && b == ZY_COLL_OK) break;
    }
    ZyMap *map = int_map(INT_TYPE);
    ZySet *set = NULL;
    ZY_CHECK(zy_set_new(INT_TYPE, &set) == ZY_COLL_OK);
    int keys[200], values[200];
    int failed = 0;
    for (int i = 0; i < 200; i++) {
        keys[i] = i;
        values[i] = i + 1;
        ZyCollCursor cursor = {0}, set_cursor = {0};
        (void)zy_map_next(map, &cursor, NULL, NULL);
        const void *p = NULL;
        (void)zy_set_next(set, &set_cursor, &p);
        for (size_t n = 0;; n++) {
            zy_test_fail_after(n);
            ZyCollStatus status = zy_map_set(map, &keys[i], &values[i]);
            zy_test_fail_never();
            if (status == ZY_COLL_OK) break;
            ZY_CHECK(status == ZY_COLL_OOM);
            failed++;
            /* Unchanged, including for a running iteration. */
            ZY_CHECK(zy_map_next(map, &cursor, NULL, NULL) != ZY_COLL_CHANGED);
            expect_map(map, keys, values, (size_t)i);
        }
        for (size_t n = 0;; n++) {
            bool added = false;
            zy_test_fail_after(n);
            ZyCollStatus status = zy_set_add(set, &keys[i], &added);
            zy_test_fail_never();
            if (status == ZY_COLL_OK) { ZY_CHECK(added); break; }
            ZY_CHECK(status == ZY_COLL_OOM && !added);
            ZY_CHECK(zy_set_length(set) == (size_t)i);
            ZY_CHECK(zy_set_next(set, &set_cursor, &p) != ZY_COLL_CHANGED);
            bool has = true;
            ZY_CHECK(zy_set_contains(set, &keys[i], &has) == ZY_COLL_OK && !has);
        }
    }
    ZY_CHECK(failed > 5);
    /* Removal never fails, even when shrinking cannot allocate. */
    zy_test_fail_after(0);
    for (int i = 0; i < 200; i++) {
        ZY_CHECK(zy_map_remove(map, &keys[i], NULL) == ZY_COLL_OK);
        ZY_CHECK(zy_set_remove(set, &keys[i]) == ZY_COLL_OK);
    }
    zy_test_fail_never();
    ZY_CHECK(zy_map_length(map) == 0 && zy_set_length(set) == 0);
    for (int i = 0; i < 200; i++) put(map, i, i + 1);
    expect_map(map, keys, values, 200);
    zy_map_free(map);
    zy_set_free(set);
    ZY_CHECK(zy_test_live_blocks() == 0);
}

void test_tables(void) {
    strings();
    collisions(COLLIDING);
    collisions(INT_TYPE);
    unhashable_and_bad();
    aliasing();
    iteration();
    sets();
    alignment();
    churn(INT_TYPE, 50, 200000);
    churn(INT_TYPE, 1, 20000);
    churn(COLLIDING, 20, 5000);
    randomized();
    toggle_one_key();
    drain_from_front();
    failures();
}
