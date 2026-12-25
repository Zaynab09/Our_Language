#include "test.h"
#include "zyron/collection.h"

#include "collections/sequence.h"
#include "collections/table.h"

#include <math.h>

/* Stand-in for the owner object of the memory module. */
static void drop(void *data, ZyAllocator allocator)
{
    (void)allocator;
    ZyCollection *owner = data;
    switch (owner->header.kind) {
    case ZY_OBJ_LIST: zy_list_free(owner->container); break;
    case ZY_OBJ_TUPLE: zy_tuple_free(owner->container); break;
    case ZY_OBJ_VECTOR: zy_vector_free(owner->container); break;
    case ZY_OBJ_MAP: zy_map_free(owner->container); break;
    default: zy_set_free(owner->container); break;
    }
}

static ZyValue adopt(ZyObjectKind kind, void *container)
{
    ZyGcObject *created = zy_heap_alloc(heap, sizeof(ZyCollection), NULL, drop);
    CHECK(created != NULL);
    *(ZyCollection *)zy_gc_data(created) = (ZyCollection){{kind}, container};
    return zy_from_object(created);
}

static void *inside(ZyValue value)
{
    return ((ZyCollection *)zy_gc_data(value.as.object))->container;
}

/* For MAP the items are key, value, key, value. */
static ZyValue make(ZyObjectKind kind, const ZyValue *items, size_t count)
{
    ZyItemType type = zy_value_item_type();
    if (kind == ZY_OBJ_TUPLE) {
        ZyTuple *tuple;
        CHECK(zy_tuple_new(type, items, count, &tuple) == ZY_COLL_OK);
        return adopt(kind, tuple);
    }
    if (kind == ZY_OBJ_VECTOR) {
        ZyVector *vector;
        CHECK(zy_vector_new(type, items, count, &vector) == ZY_COLL_OK);
        return adopt(kind, vector);
    }
    if (kind == ZY_OBJ_LIST) {
        ZyList *list;
        CHECK(zy_list_new(type, &list) == ZY_COLL_OK);
        for (size_t i = 0; i < count; i++) {
            CHECK(zy_list_append(list, &items[i]) == ZY_COLL_OK);
        }
        return adopt(kind, list);
    }
    if (kind == ZY_OBJ_SET) {
        ZySet *set;
        CHECK(zy_set_new(type, &set) == ZY_COLL_OK);
        for (size_t i = 0; i < count; i++) {
            CHECK(zy_set_add(set, &items[i], NULL) == ZY_COLL_OK);
        }
        return adopt(kind, set);
    }
    ZyMap *map;
    CHECK(zy_map_new(type, sizeof(ZyValue), &map) == ZY_COLL_OK);
    for (size_t i = 0; i < count; i += 2) {
        CHECK(zy_map_set(map, &items[i], &items[i + 1]) == ZY_COLL_OK);
    }
    return adopt(kind, map);
}

#define MAKE(kind, ...) \
    make(kind, (const ZyValue[]){__VA_ARGS__}, sizeof((const ZyValue[]){__VA_ARGS__}) / sizeof(ZyValue))
#define LIST(...) MAKE(ZY_OBJ_LIST, __VA_ARGS__)
#define TUPLE(...) MAKE(ZY_OBJ_TUPLE, __VA_ARGS__)

static ZyValue span(int64_t start, int64_t end, int64_t step)
{
    ZyGcObject *created = zy_heap_alloc(heap, sizeof(ZySpanObject), NULL, NULL);
    CHECK(created != NULL);
    ZySpanObject *data = zy_gc_data(created);
    data->header.kind = ZY_OBJ_SPAN;
    CHECK(zy_span_new(start, end, step, &data->span) == ZY_COLL_OK);
    return zy_from_object(created);
}

static bool equal(ZyValue a, ZyValue b)
{
    bool forward;
    bool backward;
    CHECK(zy_value_equal(a, b, &forward) == ZY_VAL_OK);
    CHECK(zy_value_equal(b, a, &backward) == ZY_VAL_OK && forward == backward);
    return forward;
}

static uint64_t hash(ZyValue value)
{
    uint64_t out;
    CHECK(zy_value_hash(value, &out) == ZY_VAL_OK);
    return out;
}

static bool truthy(ZyValue value)
{
    bool out;
    CHECK(zy_value_truthy(value, &out) == ZY_VAL_OK);
    return out;
}

static ZyValue nest(ZyObjectKind kind, int depth)
{
    ZyValue value = make(kind, NULL, 0);
    for (int i = 1; i < depth; i++) {
        value = make(kind, &value, 1);
    }
    return value;
}

static void test_equality(void)
{
    const ZyValue one = zy_whole(1);
    const ZyValue two = zy_whole(2);
    const ZyValue nan = zy_real(NAN);
    const ZyObjectKind sequences[] = {ZY_OBJ_LIST, ZY_OBJ_TUPLE, ZY_OBJ_VECTOR};
    for (size_t i = 0; i < 3; i++) {
        ZyObjectKind kind = sequences[i];
        CHECK(equal(MAKE(kind, one, two), MAKE(kind, zy_real(1.0), zy_octet(2))));
        CHECK(!equal(MAKE(kind, one, two), MAKE(kind, two, one)));
        CHECK(!equal(MAKE(kind, one), MAKE(kind, one, two)));
        CHECK(!equal(MAKE(kind, one), MAKE(kind, zy_logic(true))));
        CHECK(equal(make(kind, NULL, 0), make(kind, NULL, 0)));
        ZyValue with_nan = MAKE(kind, nan);
        CHECK(!equal(with_nan, with_nan));
    }
    CHECK(!equal(LIST(one), TUPLE(one)) && !equal(LIST(one), zy_nil()));
    CHECK(equal(LIST(LIST(text("a")), one), LIST(LIST(text("a")), one)));
    CHECK(!equal(LIST(LIST(text("a")), one), LIST(LIST(text("b")), one)));

    CHECK(equal(MAKE(ZY_OBJ_SET, one, two), MAKE(ZY_OBJ_SET, two, zy_real(1.0))));
    CHECK(!equal(MAKE(ZY_OBJ_SET, one, two), MAKE(ZY_OBJ_SET, one)));
    CHECK(equal(MAKE(ZY_OBJ_MAP, text("a"), LIST(one), text("b"), two),
                MAKE(ZY_OBJ_MAP, text("b"), two, text("a"), LIST(one))));
    CHECK(!equal(MAKE(ZY_OBJ_MAP, text("a"), LIST(one)), MAKE(ZY_OBJ_MAP, text("a"), LIST(two))));
    CHECK(!equal(MAKE(ZY_OBJ_MAP, text("a"), one), MAKE(ZY_OBJ_MAP, text("b"), one)));

    CHECK(equal(span(0, 5, 2), span(0, 6, 2)) && hash(span(0, 5, 2)) == hash(span(0, 6, 2)));
    CHECK(equal(span(0, 0, 1), span(9, 3, 4)) && hash(span(0, 0, 1)) == hash(span(9, 3, 4)));
    CHECK(equal(span(7, 8, 1), span(7, 9, 5)) && hash(span(7, 8, 1)) == hash(span(7, 9, 5)));
    CHECK(!equal(span(0, 5, 1), span(0, 6, 1)) && !equal(span(0, 4, 2), span(0, 2, 1)));
}

static void test_keys(void)
{
    const ZyValue one = zy_whole(1);
    CHECK(hash(TUPLE(one, text("a"))) == hash(TUPLE(zy_real(1.0), text("a"))));
    CHECK(hash(TUPLE(one, zy_whole(2))) != hash(TUPLE(zy_whole(2), one)));

    uint64_t out = 42;
    const ZyValue unhashable[] = {
        LIST(one), MAKE(ZY_OBJ_VECTOR, one), MAKE(ZY_OBJ_SET, one), MAKE(ZY_OBJ_MAP, one, one),
        zy_real(NAN), TUPLE(one, LIST(one)), TUPLE(TUPLE(zy_real(NAN)))
    };
    ZyValue map = MAKE(ZY_OBJ_MAP, TUPLE(one, text("a")), zy_whole(10));
    for (size_t i = 0; i < sizeof unhashable / sizeof unhashable[0]; i++) {
        CHECK(zy_value_hash(unhashable[i], &out) == ZY_VAL_UNHASHABLE && out == 42);
        CHECK(zy_map_set(inside(map), &unhashable[i], &one) == ZY_COLL_UNHASHABLE);
    }

    const void *found;
    ZyValue same_key = TUPLE(zy_real(1.0), text("a"));
    CHECK(zy_map_get(inside(map), &same_key, &found) == ZY_COLL_OK);
    CHECK(zy_value_identical(*(const ZyValue *)found, zy_whole(10)));
    ZyValue flag = zy_logic(true);
    CHECK(zy_map_set(inside(map), &one, &one) == ZY_COLL_OK);
    CHECK(zy_map_get(inside(map), &flag, &found) == ZY_COLL_NO_KEY);
}

static void test_depth(void)
{
    bool same = true;
    uint64_t out = 42;
    ZyValue shown = zy_whole(77);
    CHECK(equal(nest(ZY_OBJ_LIST, ZY_VALUE_MAX_DEPTH), nest(ZY_OBJ_LIST, ZY_VALUE_MAX_DEPTH)));
    CHECK(zy_value_to_text(heap, nest(ZY_OBJ_LIST, ZY_VALUE_MAX_DEPTH), &shown) == ZY_VAL_OK);
    CHECK(zy_text_view(shown)->length == 2 * ZY_VALUE_MAX_DEPTH);
    (void)hash(nest(ZY_OBJ_TUPLE, ZY_VALUE_MAX_DEPTH));

    ZyValue deep = nest(ZY_OBJ_LIST, ZY_VALUE_MAX_DEPTH + 1);
    shown = zy_whole(77);
    CHECK(zy_value_equal(deep, deep, &same) == ZY_VAL_TOO_DEEP && same);
    CHECK(zy_value_to_text(heap, deep, &shown) == ZY_VAL_TOO_DEEP);
    CHECK(zy_value_hash(nest(ZY_OBJ_TUPLE, ZY_VALUE_MAX_DEPTH + 1), &out) == ZY_VAL_TOO_DEEP);
    CHECK(zy_value_identical(shown, zy_whole(77)) && out == 42);

    /* A list that contains itself twice must fail at once, not try all paths. */
    ZyValue loop = LIST(zy_nil(), zy_nil());
    CHECK(zy_list_set(inside(loop), 0, &loop) == ZY_COLL_OK);
    CHECK(zy_list_set(inside(loop), 1, &loop) == ZY_COLL_OK);
    CHECK(zy_value_equal(loop, loop, &same) == ZY_VAL_TOO_DEEP);
    CHECK(zy_value_to_text(heap, loop, &shown) == ZY_VAL_TOO_DEEP);
    CHECK(zy_list_contains(inside(loop), &loop, &same) == ZY_COLL_ERROR);

    /* Siblings do not add up: the depth is released after each item. */
    ZyValue wide[300];
    for (size_t i = 0; i < 300; i++) {
        wide[i] = LIST(zy_nil());
    }
    CHECK(equal(make(ZY_OBJ_LIST, wide, 300), make(ZY_OBJ_LIST, wide, 300)));
}

static void test_show(void)
{
    const ZyValue one = zy_whole(1);
    const ZyObjectKind kinds[] = {ZY_OBJ_LIST, ZY_OBJ_TUPLE, ZY_OBJ_VECTOR, ZY_OBJ_SET, ZY_OBJ_MAP};
    const char *const empty[] = {"[]", "()", "[]", "set()", "{}"};
    for (size_t i = 0; i < 5; i++) {
        CHECK(shows(make(kinds[i], NULL, 0), empty[i]) && !truthy(make(kinds[i], NULL, 0)));
        CHECK(truthy(MAKE(kinds[i], zy_nil(), zy_nil())));
    }
    CHECK(!truthy(span(3, 3, 1)) && truthy(span(0, 1, 1)));

    CHECK(shows(LIST(one, zy_real(2.0), zy_nil(), zy_logic(true)), "[1, 2.0, nil, true]"));
    CHECK(shows(TUPLE(one), "(1,)") && shows(TUPLE(one, one), "(1, 1)"));
    CHECK(shows(MAKE(ZY_OBJ_VECTOR, one, one), "[1, 1]") && shows(MAKE(ZY_OBJ_SET, one), "{1}"));
    CHECK(shows(MAKE(ZY_OBJ_MAP, text("a"), LIST(one), one, zy_rune('z')), "{\"a\": [1], 1: 'z'}"));
    CHECK(shows(LIST(text("a\"b\\\n\t\r'")), "[\"a\\\"b\\\\\\n\\t\\r'\"]"));
    ZyValue zero;
    CHECK(zy_text_new(heap, "a\0b", 3, &zero) == ZY_VAL_OK);
    CHECK(shows(LIST(zero, zy_rune(0)), "[\"a\\0b\", '\\0']"));
    CHECK(shows(LIST(zy_rune('\''), text("\xD1\x8F")), "['\\'', \"\xD1\x8F\"]"));
    CHECK(shows(span(0, 5, 1), "span(0, 5)") && shows(span(5, 0, -1), "span(5, 0, -1)"));
}

void test_collection(void)
{
    test_equality();
    test_keys();
    test_depth();
    test_show();
}
