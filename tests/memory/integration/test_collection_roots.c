#include "collection_roots.h"
#include "collections/span.h"
#include "runtime_roots.h"
#include "iterator.h"
#include "zyron/closure.h"
#include "zyron/collection.h"
#include "zyron/text.h"
#include "zyron/type.h"
#include "support/check.h"

/* Stress collision handling independently of the production hash. */
static ZyCollStatus zy_colliding_hash(const void *item, void *context, uint64_t *out) {
    (void)context;
    const ZyValue *key = item;
    if (key->tag != ZY_VALUE_OBJECT) {
        return ZY_COLL_UNHASHABLE;
    }
    *out = 1;
    return ZY_COLL_OK;
}

static ZyValue zy_object(ZyGcObject *object) {
    ZY_CHECK(object);
    return zy_from_object(object);
}

static void zy_check_kind(ZyGcObject *owner, ZyObjectKind kind, ZyType type) {
    ZyValue value = zy_object(owner);
    const ZyCollection *view = zy_gc_data(owner);
    ZY_CHECK(view->container == zy_gc_collection_data(owner));
    ZY_CHECK(zy_object_kind(value) == kind);
    ZY_CHECK(zy_value_type(value) == type);
    ZY_CHECK(!zy_is_text(value));
    ZyValue result = zy_nil();
    ZY_CHECK(zy_type_coerce(type, value, &result) == ZY_VAL_OK);
    ZY_CHECK(zy_value_identical(value, result));
    ZY_CHECK(zy_type_coerce(ZY_TYPE_TEXT, value, &result) == ZY_VAL_BAD_TYPE);
}

typedef struct {
    ZyObject header;
    int number;
} ZyBox;

static ZyValue zy_box(ZyHeap *heap, int value) {
    ZyValue box = zy_object(zy_heap_alloc(heap, sizeof(ZyBox), NULL, NULL));
    ZyBox *data = zy_gc_data(box.as.object);
    *data = (ZyBox){.header.kind = ZY_OBJ_INSTANCE, .number = value};
    return box;
}

static void zy_sweep(ZyHeap *heap, size_t dead, size_t live) {
    size_t reclaimed = SIZE_MAX;
    /* Even a collection containing a large table must trace without malloc. */
    zy_test_fail_after(0);
    ZY_CHECK(zy_gc_collect(heap, &reclaimed));
    zy_test_fail_never();
    ZY_CHECK(reclaimed == dead && zy_heap_count(heap) == live);
}

static void zy_list_cycle(ZyHeap *heap) {
    ZyGcObject *owner = zy_gc_value_list_new(heap);
    ZY_CHECK(owner && zy_gc_add_root(heap, &owner));
    ZyList *list = zy_gc_collection_data(owner);
    ZyValue self = zy_object(owner);
    ZyValue child = zy_box(heap, 30);
    ZY_CHECK(zy_list_append(list, &self) == ZY_COLL_OK);
    ZY_CHECK(zy_list_append(list, &child) == ZY_COLL_OK);
    ZY_CHECK(zy_list_append(list, &child) == ZY_COLL_OK);
    ZyCollCursor cursor = {0};
    const void *entry;
    ZY_CHECK(zy_list_next(list, &cursor, &entry) == ZY_COLL_OK);
    zy_sweep(heap, 0, 2);
    zy_check_kind(owner, ZY_OBJ_LIST, ZY_TYPE_LIST);
    ZY_CHECK(zy_list_next(list, &cursor, &entry) == ZY_COLL_OK);
    ZY_CHECK(((const ZyValue *)entry)->as.object == child.as.object);
    ZY_CHECK(zy_list_remove(list, 1, NULL) == ZY_COLL_OK);
    zy_sweep(heap, 0, 2);
    ZyValue empty = {.tag = ZY_VALUE_NIL};
    ZY_CHECK(zy_list_set(list, 1, &empty) == ZY_COLL_OK);
    zy_sweep(heap, 1, 1);
    ZY_CHECK(zy_gc_remove_root(heap, &owner));
    zy_sweep(heap, 1, 0);
}

static void zy_nested_sequences(ZyHeap *heap) {
    ZyVector *vector;
    ZyTuple *tuple;
    ZyValue child = zy_box(heap, 7);
    ZY_CHECK(zy_vector_new(zy_value_item_type(), &child, 1, &vector) == ZY_COLL_OK);
    ZyValue inner = zy_object(zy_gc_adopt_vector(heap, vector, zy_gc_trace_value));
    ZY_CHECK(zy_tuple_new(zy_value_item_type(), &inner, 1, &tuple) == ZY_COLL_OK);
    ZyGcObject *outer = zy_gc_adopt_tuple(heap, tuple, zy_gc_trace_value);
    ZY_CHECK(outer && zy_gc_retain(heap, outer));
    zy_sweep(heap, 0, 3);
    zy_check_kind(outer, ZY_OBJ_TUPLE, ZY_TYPE_TUPLE);
    zy_check_kind(inner.as.object, ZY_OBJ_VECTOR, ZY_TYPE_VECTOR);
    ZY_CHECK(zy_gc_collection_data(outer) == tuple);
    ZY_CHECK(((const ZyBox *)zy_gc_data(child.as.object))->number == 7);
    /* A cycle can cross an immutable tuple and a mutable vector. */
    ZyValue parent = zy_object(outer);
    ZY_CHECK(zy_vector_set(vector, 0, &parent) == ZY_COLL_OK);
    zy_sweep(heap, 1, 2);
    ZY_CHECK(zy_gc_release(heap, outer));
    zy_sweep(heap, 2, 0);
}

static void zy_map_edges(ZyHeap *heap) {
    ZyMap *map;
    ZY_CHECK(zy_map_new(zy_value_item_type(), sizeof(ZyValue), &map) == ZY_COLL_OK);
    ZyGcObject *owner = zy_gc_adopt_map(heap, map, zy_gc_trace_value, zy_gc_trace_value);
    ZY_CHECK(owner && zy_gc_add_root(heap, &owner));
    ZyValue key = zy_box(heap, 1);
    ZyValue value = zy_box(heap, 2);
    ZY_CHECK(zy_map_set(map, &key, &value) == ZY_COLL_OK);
    zy_sweep(heap, 0, 3);
    zy_check_kind(owner, ZY_OBJ_MAP, ZY_TYPE_MAP);
    ZyValue next = zy_box(heap, 3);
    ZY_CHECK(zy_map_set(map, &key, &next) == ZY_COLL_OK);
    zy_sweep(heap, 1, 3);
    const void *entry;
    ZY_CHECK(zy_map_get(map, &key, &entry) == ZY_COLL_OK);
    ZY_CHECK(((const ZyValue *)entry)->as.object == next.as.object);
    ZY_CHECK(zy_map_remove(map, &key, NULL) == ZY_COLL_OK);
    zy_sweep(heap, 2, 1);
    ZY_CHECK(zy_gc_remove_root(heap, &owner));
    zy_sweep(heap, 1, 0);
}

static void zy_set_rebuild(ZyHeap *heap) {
    ZySet *set;
    ZyItemType collisions = zy_value_item_type();
    collisions.hash = zy_colliding_hash;
    ZY_CHECK(zy_set_new(collisions, &set) == ZY_COLL_OK);
    ZyGcObject *owner = zy_gc_adopt_set(heap, set, zy_gc_trace_value);
    ZY_CHECK(owner && zy_gc_retain(heap, owner));
    ZyValue keys[64];
    for (size_t i = 0; i < 64; i++) {
        keys[i] = zy_box(heap, (int)i);
        bool added;
        ZY_CHECK(zy_set_add(set, &keys[i], &added) == ZY_COLL_OK && added);
        ZY_CHECK(zy_set_add(set, &keys[i], &added) == ZY_COLL_OK && !added);
    }
    zy_sweep(heap, 0, 65);
    zy_check_kind(owner, ZY_OBJ_SET, ZY_TYPE_SET);
    for (size_t i = 0; i < 63; i++) {
        ZY_CHECK(zy_set_remove(set, &keys[i]) == ZY_COLL_OK);
    }
    zy_sweep(heap, 63, 2);
    ZY_CHECK(((const ZyBox *)zy_gc_data(keys[63].as.object))->number == 63);
    ZY_CHECK(zy_gc_release(heap, owner));
    zy_sweep(heap, 2, 0);
}

/* Equal replacements keep the original key. Only the map is rooted. */
static void zy_value_keys(ZyHeap *heap) {
    ZyMap *map;
    ZySet *set;
    ZY_CHECK(zy_map_new(zy_value_item_type(), sizeof(ZyValue), &map) == ZY_COLL_OK);
    ZY_CHECK(zy_set_new(zy_value_item_type(), &set) == ZY_COLL_OK);
    ZyValue table = zy_object(zy_gc_adopt_map(heap, map, zy_gc_trace_value, zy_gc_trace_value));
    ZyValue members = zy_object(zy_gc_adopt_set(heap, set, zy_gc_trace_value));
    ZY_CHECK(zy_gc_add_source(heap, &table, zy_gc_trace_value));
    zy_check_kind(table.as.object, ZY_OBJ_MAP, ZY_TYPE_MAP);
    zy_check_kind(members.as.object, ZY_OBJ_SET, ZY_TYPE_SET);

    ZyValue first, duplicate;
    ZY_CHECK(zy_text_new(heap, "key", 3, &first) == ZY_VAL_OK);
    ZY_CHECK(zy_text_new(heap, "key", 3, &duplicate) == ZY_VAL_OK);
    ZY_CHECK(!zy_value_identical(first, duplicate));
    ZyValue one = zy_whole(1), real = zy_real(1.0), yes = zy_logic(true);
    ZY_CHECK(zy_map_set(map, &first, &one) == ZY_COLL_OK);
    ZY_CHECK(zy_map_set(map, &duplicate, &members) == ZY_COLL_OK);
    bool added;
    ZY_CHECK(zy_set_add(set, &one, &added) == ZY_COLL_OK && added);
    ZY_CHECK(zy_set_add(set, &real, &added) == ZY_COLL_OK && !added);
    ZY_CHECK(zy_set_add(set, &yes, &added) == ZY_COLL_OK && added);
    ZY_CHECK(zy_set_add(set, &table, NULL) == ZY_COLL_UNHASHABLE);
    ZY_CHECK(zy_map_set(map, &members, &first) == ZY_COLL_UNHASHABLE);
    ZY_CHECK(zy_set_length(set) == 2 && zy_map_length(map) == 1);

    zy_sweep(heap, 1, 3); /* map -> original text key and set */
    const void *found;
    ZY_CHECK(zy_map_get(map, &first, &found) == ZY_COLL_OK);
    ZY_CHECK(zy_value_identical(*(const ZyValue *)found, members));
    bool present;
    ZY_CHECK(zy_set_contains(set, &real, &present) == ZY_COLL_OK && present);
    ZY_CHECK(zy_gc_remove_root(heap, &table));
    zy_sweep(heap, 3, 0);
}

static void zy_nested_value_callbacks(ZyHeap *heap) {
    ZyValue a = zy_object(zy_gc_value_list_new(heap));
    ZyValue b = zy_object(zy_gc_value_list_new(heap));
    ZyList *left = zy_gc_collection_data(a.as.object);
    ZyList *right = zy_gc_collection_data(b.as.object);
    ZySet *set;
    ZY_CHECK(zy_set_new(zy_value_item_type(), &set) == ZY_COLL_OK);
    ZY_CHECK(zy_gc_adopt_set(heap, set, zy_gc_trace_value));
    ZY_CHECK(zy_list_append(left, &a) == ZY_COLL_OK);
    ZY_CHECK(zy_list_append(right, &b) == ZY_COLL_OK);
    /* Each list contains itself. A fresh context per callback would recurse
     * forever instead of reporting the original Value error to the caller. */
    bool equal = true;
    ZY_CHECK(zy_value_equal(a, b, &equal) == ZY_VAL_TOO_DEEP && equal);
    ZY_CHECK(zy_value_equal(a, a, &equal) == ZY_VAL_TOO_DEEP && equal);
    ZY_CHECK(zy_list_equal(left, right, NULL, &equal) == ZY_COLL_ERROR);
    ZY_CHECK(equal);
    ZY_CHECK(zy_set_add(set, &a, NULL) == ZY_COLL_UNHASHABLE);
    ZY_CHECK(zy_set_length(set) == 0);
    zy_sweep(heap, 3, 0);
}

static void zy_nested_tuple_keys(ZyHeap *heap) {
    ZyItemType items = zy_value_item_type();
    ZySet *set;
    ZY_CHECK(zy_set_new(items, &set) == ZY_COLL_OK);
    ZyValue root = zy_object(zy_gc_adopt_set(heap, set, zy_gc_trace_value));
    ZY_CHECK(zy_gc_add_source(heap, &root, zy_gc_trace_value));
    ZyValue keys[] = {zy_whole(1), zy_real(1.0)};
    for (size_t i = 0; i < 2; ++i) {
        for (size_t level = 0; level < 2; ++level) {
            ZyTuple *tuple;
            ZY_CHECK(zy_tuple_new(items, &keys[i], 1, &tuple) == ZY_COLL_OK);
            keys[i] = zy_object(zy_gc_adopt_tuple(heap, tuple, zy_gc_trace_value));
        }
    }
    uint64_t a, b;
    ZY_CHECK(zy_value_hash(keys[0], &a) == ZY_VAL_OK);
    ZY_CHECK(zy_value_hash(keys[1], &b) == ZY_VAL_OK && a == b);
    bool added;
    ZY_CHECK(zy_set_add(set, &keys[0], &added) == ZY_COLL_OK && added);
    ZY_CHECK(zy_set_add(set, &keys[1], &added) == ZY_COLL_OK && !added);
    zy_sweep(heap, 2, 3); /* only the first key and its nested tuple survive */
    bool found;
    ZY_CHECK(zy_set_contains(set, &keys[0], &found) == ZY_COLL_OK && found);
    ZY_CHECK(zy_gc_remove_root(heap, &root));
    zy_sweep(heap, 3, 0);
}

static void zy_value_list_failures(ZyHeap *heap) {
    size_t before = zy_test_live_blocks();
    ZY_CHECK(!zy_gc_value_list_new(NULL));
    /* Fail the native list allocation, then the GC owner allocation. */
    for (size_t allowed = 0; allowed < 2; ++allowed) {
        zy_test_fail_after(allowed);
        ZyGcObject *owner = zy_gc_value_list_new(heap);
        zy_test_fail_never();
        ZY_CHECK(!owner && zy_heap_count(heap) == 0);
        ZY_CHECK(zy_test_live_blocks() == before);
    }
    ZY_CHECK(zy_gc_value_list_new(heap));
    zy_sweep(heap, 1, 0);
}

static void zy_transfer_failure(ZyHeap *heap) {
    ZyList *list;
    ZyItemType integers = {.size = sizeof(int)};
    ZY_CHECK(zy_list_new(integers, &list) == ZY_COLL_OK);
    ZY_CHECK(!zy_gc_adopt_list(heap, NULL, NULL));
    zy_test_fail_after(0);
    ZY_CHECK(!zy_gc_adopt_list(heap, list, NULL));
    zy_test_fail_never();
    ZY_CHECK(zy_heap_count(heap) == 0);
    int item = 88;
    ZY_CHECK(zy_list_append(list, &item) == ZY_COLL_OK);
    ZyGcObject *owner = zy_gc_adopt_list(heap, list, NULL);
    ZY_CHECK(owner && zy_gc_retain(heap, owner));
    zy_sweep(heap, 0, 1);
    /* Destroying the heap must drop even a retained container. */
}

static bool zy_abort;

static void zy_trace_or_stop(const void *data, ZyVisit visit, void *context) {
    if (zy_abort) {
        zy_gc_abort_trace(context);
        return;
    }
    zy_gc_trace_value(data, visit, context);
}

static void zy_incomplete_trace(ZyHeap *heap) {
    ZyList *list;
    ZY_CHECK(zy_list_new(zy_value_item_type(), &list) == ZY_COLL_OK);
    ZyGcObject *owner = zy_gc_adopt_list(heap, list, zy_trace_or_stop);
    ZY_CHECK(owner && zy_gc_retain(heap, owner));
    ZyValue child = zy_box(heap, 5);
    ZY_CHECK(zy_list_append(list, &child) == ZY_COLL_OK);
    zy_box(heap, 6);
    zy_abort = true;
    size_t freed = SIZE_MAX;
    ZY_CHECK(!zy_gc_collect(heap, &freed) && freed == 0);
    ZY_CHECK(zy_heap_count(heap) == 3);
    zy_abort = false;
    zy_sweep(heap, 1, 2);
    ZY_CHECK(((const ZyBox *)zy_gc_data(child.as.object))->number == 5);
    ZY_CHECK(zy_gc_release(heap, owner));
    zy_sweep(heap, 2, 0);
}

static void zy_value_span(ZyHeap *heap) {
    ZyNumberSpan range;
    ZY_CHECK(zy_span_new(1, 6, 2, &range) == ZY_COLL_OK);
    uint64_t index = 0;
    int64_t item;
    ZY_CHECK(zy_span_next(range, &index, &item) == ZY_COLL_OK && item == 1);
    zy_sweep(heap, 0, 0);
    ZY_CHECK(zy_span_next(range, &index, &item) == ZY_COLL_OK && item == 3);
}

static ZyStep zy_return_result(void *frame, ZyResult input) {
    ZY_CHECK(input.signal == ZY_START);
    return (ZyStep){ZY_RETURN, NULL, frame};
}

static ZyIterResult zy_list_read(const void *source, size_t index) {
    const void *item;
    ZyCollStatus status = zy_list_get(source, index, &item);
    if (status == ZY_COLL_OK) {
        return (ZyIterResult){ZY_ITER_OK, item};
    }
    return (ZyIterResult){status == ZY_COLL_INDEX ? ZY_ITER_DONE : ZY_ITER_ERROR, NULL};
}

static void zy_async_list_iterator(ZyHeap *heap) {
    ZyValue result = zy_object(zy_gc_value_list_new(heap));
    ZyList *list = zy_gc_collection_data(result.as.object);
    ZyValue cell = zy_object(zy_cell_new(heap, (ZyValue){
        .tag = ZY_VALUE_WHOLE, .as.whole = 73
    }));
    ZY_CHECK(zy_list_append(list, &cell) == ZY_COLL_OK);
    ZyEventLoop loop = {0};
    ZyGcTask task = {0};
    /* Publish the temporary until the scheduler owns the result. */
    ZY_CHECK(zy_gc_add_source(heap, &result, zy_gc_trace_value));
    ZY_CHECK(zy_gc_task_start(heap, &loop, &task,
                              (ZyCoroutine){zy_return_result, &result}, zy_gc_trace_value));
    ZY_CHECK(zy_run(&loop) && task.task.state == ZY_DONE);
    ZY_CHECK(zy_gc_remove_root(heap, &result));
    zy_sweep(heap, 0, 2);

    const ZyValue *received = task.task.result.payload;
    ZyGcObject *owner = received->as.object;
    ZY_CHECK(zy_gc_retain(heap, owner));
    ZyIterator cursor = zy_iter((ZyIterable){zy_gc_collection_data(owner), zy_list_read});
    ZY_CHECK(zy_gc_task_detach(&task));
    zy_sweep(heap, 0, 2);
    ZyIterResult item = zy_next(&cursor);
    ZY_CHECK(item.status == ZY_ITER_OK);
    const ZyValue *value = item.item;
    const ZyCell *borrowed = zy_gc_data(value->as.object);
    ZY_CHECK(zy_object_kind(*value) == ZY_OBJ_CELL);
    ZY_CHECK(borrowed->value.as.whole == 73);
    ZY_CHECK(zy_next(&cursor).status == ZY_ITER_DONE);
    ZY_CHECK(zy_gc_release(heap, owner));
    zy_sweep(heap, 2, 0);
}

int main(void) {
    zy_test_start();
    void (*const scenarios[])(ZyHeap *) = {
        zy_list_cycle, zy_nested_sequences, zy_map_edges, zy_set_rebuild,
        zy_value_keys, zy_nested_value_callbacks, zy_nested_tuple_keys, zy_transfer_failure,
        zy_value_list_failures, zy_incomplete_trace, zy_value_span, zy_async_list_iterator
    };
    size_t count = sizeof(scenarios) / sizeof(scenarios[0]);
    for (size_t i = 0; i < count; i++) {
        ZyHeap *heap = zy_heap_create(zy_default_allocator());
        ZY_CHECK(heap);
        scenarios[i](heap);
        zy_heap_destroy(heap);
        ZY_CHECK(zy_test_live_blocks() == 0);
    }
    printf("GC collections: %zu scenarios passed, 5 object kinds verified, zero live blocks\n",
           count);
    return EXIT_SUCCESS;
}
