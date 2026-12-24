#include "iterator_internal.h"
#include "collections/sequence.h"
#include "memory/gc.h"

#include <assert.h>
#include <stdio.h>
#ifdef NDEBUG
#error "Iterator tests require active assertions"
#endif

static void expect_whole(ZyValue iterator, int64_t expected)
{
    ZyValue value = zy_nil();
    assert(zy_next(iterator, &value) == ZY_ITER_OK);
    assert(value.tag == ZY_VALUE_WHOLE && value.as.whole == expected);
}

static void expect_terminal(ZyValue iterator, ZyIterStatus status)
{
    ZyValue value = zy_whole(42);
    assert(zy_next(iterator, &value) == status && zy_next(iterator, &value) == status);
    assert(value.tag == ZY_VALUE_WHOLE && value.as.whole == 42);
}

/* Test the cursor below the language-value adapter using native span storage.
 * After opening both cursors, only their trace callbacks can keep it alive. */
static void span_roots(ZyHeap *heap)
{
    ZyGcObject *owner = zy_heap_alloc(heap, sizeof(ZyNumberSpan), NULL, NULL);
    assert(owner);
    ZyNumberSpan *span = zy_gc_data(owner);
    assert(zy_span_new(7, -2, -3, span) == ZY_COLL_OK);
    ZyValue a, b;
    assert(zy_iterator_open(heap, owner, ZY_OBJ_SPAN, span, &a) == ZY_ITER_OK);
    assert(zy_iterator_open(heap, owner, ZY_OBJ_SPAN, span, &b) == ZY_ITER_OK);
    assert(zy_gc_add_root(heap, &a.as.object) && zy_gc_add_root(heap, &b.as.object));
    expect_whole(a, 7);
    size_t reclaimed;
    assert(zy_gc_collect(heap, &reclaimed) && reclaimed == 0);
    expect_whole(a, 4);
    expect_whole(a, 1);
    expect_terminal(a, ZY_ITER_DONE);
    assert(zy_gc_collect(heap, &reclaimed) && reclaimed == 0);
    expect_whole(b, 7);
    assert(zy_gc_remove_root(heap, &b.as.object));
    assert(zy_gc_collect(heap, &reclaimed) && reclaimed == 2);
    expect_terminal(a, ZY_ITER_DONE);
    assert(zy_gc_remove_root(heap, &a.as.object));
    assert(zy_gc_collect(heap, &reclaimed) && reclaimed == 1);
}

static void native_list(ZyHeap *heap)
{
    /* A native buffer lives for this whole test. Both cursors borrow it. */
    ZyList *list;
    assert(zy_list_new((ZyItemType){.size = sizeof(ZyValue)}, &list) == ZY_COLL_OK);
    ZyGcObject *owner = zy_heap_alloc(heap, sizeof(ZyList *), NULL, NULL);
    assert(owner);
    *(ZyList **)zy_gc_data(owner) = list;
    ZyValue iterator, value = zy_whole(42);
    assert(zy_iterator_open(heap, owner, ZY_OBJ_LIST, list, &iterator) == ZY_ITER_OK);
    expect_terminal(iterator, ZY_ITER_DONE);
    ZyValue nil = zy_nil();
    assert(zy_list_append(list, &nil) == ZY_COLL_OK);
    expect_terminal(iterator, ZY_ITER_DONE);
    assert(zy_iterator_open(heap, owner, ZY_OBJ_LIST, list, &iterator) == ZY_ITER_OK);
    assert(zy_next(iterator, &value) == ZY_ITER_OK && value.tag == ZY_VALUE_NIL);
    assert(zy_list_append(list, &nil) == ZY_COLL_OK);
    expect_terminal(iterator, ZY_ITER_ERROR);
    assert(zy_gc_collect(heap, NULL));
    zy_list_free(list);
}

static void fixed_sequences(ZyHeap *heap)
{
    const ZyValue items[] = {zy_nil(), zy_whole(20)};
    const ZyObjectKind kinds[] = {ZY_OBJ_TUPLE, ZY_OBJ_VECTOR};
    for (size_t k = 0; k < 2; k++) {
        for (size_t n = 0; n <= 2; n += 2) {
            ZyItemType type = {.size = sizeof(ZyValue)};
            ZyTuple *tuple = NULL;
            ZyVector *vector = NULL;
            const void *storage;
            if (kinds[k] == ZY_OBJ_TUPLE) {
                assert(zy_tuple_new(type, items, n, &tuple) == ZY_COLL_OK);
                storage = tuple;
            } else {
                assert(zy_vector_new(type, items, n, &vector) == ZY_COLL_OK);
                storage = vector;
            }
            ZyGcObject *owner = zy_heap_alloc(heap, sizeof storage, NULL, NULL);
            assert(owner);
            *(const void **)zy_gc_data(owner) = storage;
            ZyValue iterator, value = zy_whole(1);
            assert(zy_iterator_open(heap, owner, kinds[k], storage, &iterator) == ZY_ITER_OK);
            if (n) {
                assert(zy_next(iterator, &value) == ZY_ITER_OK && value.tag == ZY_VALUE_NIL);
                expect_whole(iterator, 20);
            }
            expect_terminal(iterator, ZY_ITER_DONE);
            assert(zy_gc_collect(heap, NULL));
            zy_tuple_free(tuple);
            zy_vector_free(vector);
        }
    }
}

int main(void)
{
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    assert(heap);
    span_roots(heap);
    native_list(heap);
    fixed_sequences(heap);
    expect_terminal(zy_nil(), ZY_ITER_ERROR);
    assert(zy_heap_count(heap) == 0);
    zy_heap_destroy(heap);
    puts("OK: list, tuple, vector, nil, mutation, lazy span, independent cursors and GC roots");
}
