#include "zyron/iterator.h"
#include "classes.h"
#include "collection_roots.h"
#include "zyron/collection.h"
#include "zyron/text.h"

#include <assert.h>
#include <stdio.h>
#ifdef NDEBUG
#error "Iterator tests require active assertions"
#endif

static void trace_item(const void *slot, ZyVisit visit, void *context)
{
    const ZyValue *value = slot;
    if (value->tag == ZY_VALUE_OBJECT) visit(value->as.object, context);
}

static ZyGcObject *collection(ZyHeap *heap, ZyObjectKind kind, ZyValue *items, size_t n)
{
    ZyItemType type = zy_value_item_type();
    switch (kind) {
    case ZY_OBJ_LIST: {
        ZyList *list;
        assert(zy_list_new(type, &list) == ZY_COLL_OK);
        for (size_t i = 0; i < n; i++) assert(zy_list_append(list, &items[i]) == ZY_COLL_OK);
        return zy_gc_adopt_list(heap, list, trace_item);
    }
    case ZY_OBJ_TUPLE: {
        ZyTuple *tuple;
        assert(zy_tuple_new(type, items, n, &tuple) == ZY_COLL_OK);
        return zy_gc_adopt_tuple(heap, tuple, trace_item);
    }
    case ZY_OBJ_VECTOR: {
        ZyVector *vector;
        assert(zy_vector_new(type, items, n, &vector) == ZY_COLL_OK);
        return zy_gc_adopt_vector(heap, vector, trace_item);
    }
    case ZY_OBJ_MAP: {
        ZyMap *map;
        ZyValue value = zy_logic(true);
        assert(zy_map_new(type, sizeof value, &map) == ZY_COLL_OK);
        for (size_t i = 0; i < n; i++) assert(zy_map_set(map, &items[i], &value) == ZY_COLL_OK);
        return zy_gc_adopt_map(heap, map, trace_item, trace_item);
    }
    case ZY_OBJ_SET: {
        ZySet *set;
        assert(zy_set_new(type, &set) == ZY_COLL_OK);
        for (size_t i = 0; i < n; i++) assert(zy_set_add(set, &items[i], NULL) == ZY_COLL_OK);
        return zy_gc_adopt_set(heap, set, trace_item);
    }
    default: return NULL;
    }
}

static void traversal(ZyHeap *heap, ZyGcObject *owner, const ZyValue *expected, size_t count)
{
    assert(owner);
    ZyValue a, b, value = zy_nil();
    assert(zy_iter(heap, zy_from_object(owner), &a) == ZY_ITER_OK);
    assert(zy_iter(heap, zy_from_object(owner), &b) == ZY_ITER_OK);
    assert(a.as.object != b.as.object);
    /* Keep a via an actual Umed class attribute, b via a native root slot. */
    ZyClass *cls;
    assert(zy_class_new(heap, "Consumer", NULL, 0, &cls) == ZY_CLASS_OK);
    ZyMember member = {.kind = ZY_MEMBER_VALUE, .value = a.as.object};
    assert(zy_class_define(cls, "cursor", member) == ZY_CLASS_OK);
    ZyGcObject *root = zy_class_object(cls);
    assert(zy_gc_add_root(heap, &root) && zy_gc_add_root(heap, &b.as.object));
    assert(zy_gc_collect(heap, NULL));
    for (size_t i = 0; i < count; i++) {
        assert(zy_next(a, &value) == ZY_ITER_OK && zy_value_identical(value, expected[i]));
    }
    value = zy_whole(42);
    assert(zy_next(a, &value) == ZY_ITER_DONE && zy_next(a, &value) == ZY_ITER_DONE);
    assert(value.tag == ZY_VALUE_WHOLE && value.as.whole == 42);
    assert(zy_gc_collect(heap, NULL));
    for (size_t i = 0; i < count; i++) {
        assert(zy_next(b, &value) == ZY_ITER_OK && zy_value_identical(value, expected[i]));
        if (value.tag == ZY_VALUE_OBJECT) assert(zy_text_view(value)->length == 4);
    }
    assert(zy_next(b, &value) == ZY_ITER_DONE);
    assert(zy_gc_remove_root(heap, &root) && zy_gc_remove_root(heap, &b.as.object));
    assert(zy_gc_collect(heap, NULL) && zy_heap_count(heap) == 0);
}

static void table_mutation(ZyHeap *heap, ZyObjectKind kind)
{
    ZyValue keys[] = {zy_nil(), zy_whole(7)};
    ZyGcObject *owner = collection(heap, kind, keys, 2);
    assert(owner);
    ZyValue iter, item;
    assert(zy_iter(heap, zy_from_object(owner), &iter) == ZY_ITER_OK);
    assert(zy_gc_add_root(heap, &iter.as.object));
    assert(zy_next(iter, &item) == ZY_ITER_OK && item.tag == ZY_VALUE_NIL);

    /* Numeric equality crosses tags. The original whole key keeps its place. */
    void *table = zy_gc_collection_data(owner);
    ZyValue equal_key = zy_real(7.0);
    if (kind == ZY_OBJ_MAP) {
        ZyValue replacement = zy_whole(99);
        assert(zy_map_set(table, &equal_key, &replacement) == ZY_COLL_OK);
    } else {
        bool added = true;
        assert(zy_set_add(table, &equal_key, &added) == ZY_COLL_OK && !added);
    }
    assert(zy_next(iter, &item) == ZY_ITER_OK && zy_value_identical(item, keys[1]));

    if (kind == ZY_OBJ_MAP)
        assert(zy_map_remove(table, &keys[0], NULL) == ZY_COLL_OK);
    else
        assert(zy_set_remove(table, &keys[0]) == ZY_COLL_OK);
    assert(zy_next(iter, &item) == ZY_ITER_ERROR && zy_value_identical(item, keys[1]));
    assert(zy_gc_collect(heap, NULL) && zy_heap_count(heap) == 1);
    assert(zy_next(iter, &item) == ZY_ITER_ERROR && zy_value_identical(item, keys[1]));
    assert(zy_gc_remove_root(heap, &iter.as.object));
    assert(zy_gc_collect(heap, NULL) && zy_heap_count(heap) == 0);
}

int main(void)
{
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    assert(heap);
    const ZyObjectKind kinds[] = {ZY_OBJ_LIST, ZY_OBJ_TUPLE, ZY_OBJ_VECTOR, ZY_OBJ_MAP, ZY_OBJ_SET};
    for (size_t i = 0; i < sizeof kinds / sizeof *kinds; i++) {
        ZyValue items[] = {zy_whole(10), zy_nil(), zy_nil()};
        traversal(heap, collection(heap, kinds[i], NULL, 0), NULL, 0);
        assert(zy_text_new(heap, "live", 4, &items[2]) == ZY_VAL_OK);
        traversal(heap, collection(heap, kinds[i], items, 3), items, 3);
    }
    table_mutation(heap, ZY_OBJ_MAP);
    table_mutation(heap, ZY_OBJ_SET);
    ZyValue numbers[] = {zy_whole(9), zy_whole(6), zy_whole(3)};
    for (size_t count = 0; count <= 3; count += 3) {
        ZyGcObject *owner = zy_heap_alloc(heap, sizeof(ZySpanObject), NULL, NULL);
        assert(owner);
        ZySpanObject *box = zy_gc_data(owner);
        box->header.kind = ZY_OBJ_SPAN;
        assert(zy_span_new(9, count ? 0 : 9, -3, &box->span) == ZY_COLL_OK);
        traversal(heap, owner, numbers, count);
    }
    ZyValue untouched = zy_whole(42);
    assert(zy_iter(heap, zy_nil(), &untouched) == ZY_ITER_ERROR && untouched.as.whole == 42);
    zy_heap_destroy(heap);
    puts("OK: boxed iteration over six collection kinds and transitive GC roots");
}
