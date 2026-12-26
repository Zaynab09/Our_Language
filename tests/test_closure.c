#undef NDEBUG /* keep assert active in Release builds */
#include "memory/gc.h"
#include "zyron/closure.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

/* Counts live blocks and can refuse the allocation number fail_at. */
typedef struct {
    long live, calls, fail_at;
} Counter;

static void *count_allocate(void *context, size_t bytes)
{
    Counter *counter = context;
    if (++counter->calls == counter->fail_at) {
        return NULL;
    }
    void *ptr = malloc(bytes);
    counter->live += ptr != NULL;
    return ptr;
}

static void count_release(void *context, void *ptr)
{
    Counter *counter = context;
    counter->live -= ptr != NULL;
    free(ptr);
}

static ZyHeap *new_heap(Counter *counter)
{
    ZyHeap *heap = zy_heap_create(
        (ZyAllocator){counter, count_allocate, count_release});
    assert(heap != NULL);
    return heap;
}

static ZyValue whole(int64_t n)
{
    return (ZyValue){.tag = ZY_VALUE_WHOLE, .as.whole = n};
}

static ZyValue object(ZyGcObject *o)
{
    assert(o != NULL);
    return (ZyValue){.tag = ZY_VALUE_OBJECT, .as.object = o};
}

static ZyValue *cell_value(ZyGcObject *closure, size_t index)
{
    ZyClosure *c = zy_gc_data(closure);
    assert(index < c->cell_count);
    return &((ZyCell *)zy_gc_data(c->cells[index]))->value;
}

static const ZyFunction fn = {"f", 0, 0, NULL, 0};
static const ZyCapture first_local[] = {{.index = 0, .from_local = true}};

/* func make_multiplier(factor): func multiply(x): give factor * x */
static ZyGcObject *make_multiplier(ZyHeap *heap, int64_t factor)
{
    ZyValue locals[] = {object(zy_cell_new(heap, whole(factor)))};
    return zy_closure_new(heap, &fn, first_local, 1, locals, NULL);
}

static void test_outlives_the_outer_call(void)
{
    Counter counter = {0};
    ZyHeap *heap = new_heap(&counter);
    ZyGcObject *twice = NULL, *triple = NULL;
    assert(zy_gc_add_root(heap, &twice) && zy_gc_add_root(heap, &triple));

    twice = make_multiplier(heap, 2);
    triple = make_multiplier(heap, 3);
    size_t freed = 99;
    assert(zy_gc_collect(heap, &freed) && freed == 0);

    /* Each call of make_multiplier has its own cell. */
    assert(cell_value(twice, 0)->as.whole * 5 == 10);
    assert(cell_value(triple, 0)->as.whole * 5 == 15);
    assert(((ZyClosure *)zy_gc_data(twice))->function == &fn);

    twice = NULL;
    assert(zy_gc_collect(heap, &freed) && freed == 2); /* closure and cell */
    assert(cell_value(triple, 0)->as.whole == 3);

    zy_heap_destroy(heap);
    assert(counter.live == 0);
}

static void test_shared_variable(void)
{
    Counter counter = {0};
    ZyHeap *heap = new_heap(&counter);

    /* x = 1; two functions capture x; then x = 2 in the outer function */
    ZyValue locals[] = {object(zy_cell_new(heap, whole(1)))};
    ZyGcObject *a = zy_closure_new(heap, &fn, first_local, 1, locals, NULL);
    ZyGcObject *b = zy_closure_new(heap, &fn, first_local, 1, locals, NULL);
    assert(a != NULL && b != NULL);
    ((ZyCell *)zy_gc_data(locals[0].as.object))->value = whole(2);
    assert(cell_value(a, 0)->as.whole == 2 && cell_value(b, 0)->as.whole == 2);

    zy_heap_destroy(heap);
    assert(counter.live == 0);
}

/* The lists come from the symbol table: outer(a, b) > middle(m) > inner(). */
static void test_through_middle_function(void)
{
    ZyScope *global = zy_scope_new(NULL);
    ZyScope *outer = zy_scope_new(global);
    ZyScope *middle = zy_scope_new(outer);
    ZyScope *inner = zy_scope_new(middle);
    assert(global != NULL && outer != NULL && middle != NULL && inner != NULL);
    assert(zy_scope_declare(outer, "a") == 0);
    assert(zy_scope_declare(outer, "b") == 1);
    assert(zy_scope_declare(middle, "m") == 0);
    int b = zy_scope_capture(inner, "b");
    int m = zy_scope_capture(inner, "m");
    int a = zy_scope_capture(inner, "a");
    assert(a >= 0 && b >= 0 && m >= 0);

    Counter counter = {0};
    ZyHeap *heap = new_heap(&counter);
    ZyGcObject *result = NULL;
    assert(zy_gc_add_root(heap, &result));

    ZyValue outer_locals[] = {object(zy_cell_new(heap, whole(10))),
                              object(zy_cell_new(heap, whole(20)))};
    ZyGcObject *middle_closure = zy_closure_new(
        heap, &fn, middle->captures, middle->capture_count, outer_locals, NULL);
    assert(middle_closure != NULL);
    ZyValue middle_locals[] = {object(zy_cell_new(heap, whole(30)))};
    result = zy_closure_new(heap, &fn, inner->captures, inner->capture_count,
                            middle_locals, zy_gc_data(middle_closure));
    assert(result != NULL);

    size_t freed = 0;
    assert(zy_gc_collect(heap, &freed) && freed == 1); /* only middle dies */
    assert(cell_value(result, (size_t)a)->as.whole == 10);
    assert(cell_value(result, (size_t)b)->as.whole == 20);
    assert(cell_value(result, (size_t)m)->as.whole == 30);

    zy_heap_destroy(heap);
    assert(counter.live == 0);
    zy_scope_free(inner);
    zy_scope_free(middle);
    zy_scope_free(outer);
    zy_scope_free(global);
}

/* A nested function that calls itself: closure -> cell -> same closure. */
static void test_recursive_closure_is_collected(void)
{
    Counter counter = {0};
    ZyHeap *heap = new_heap(&counter);
    ZyGcObject *root = NULL;
    assert(zy_gc_add_root(heap, &root));

    ZyValue locals[] = {object(zy_cell_new(heap, (ZyValue){.tag = ZY_VALUE_NIL}))};
    root = zy_closure_new(heap, &fn, first_local, 1, locals, NULL);
    assert(root != NULL);
    *cell_value(root, 0) = object(root);

    size_t freed = 99;
    assert(zy_gc_collect(heap, &freed) && freed == 0);
    assert(cell_value(root, 0)->as.object == root);
    root = NULL;
    assert(zy_gc_collect(heap, &freed) && freed == 2);
    assert(zy_heap_count(heap) == 0);

    zy_heap_destroy(heap);
    assert(counter.live == 0);
}

/* The Value API reads the kind from the start of the object. */
static ZyObjectKind kind_of(ZyGcObject *o)
{
    assert(o != NULL);
    return ((const ZyObject *)zy_gc_data(o))->kind;
}

static void test_object_kinds(void)
{
    Counter counter = {0};
    ZyHeap *heap = new_heap(&counter);

    ZyValue locals[] = {object(zy_cell_new(heap, whole(1)))};
    assert(kind_of(locals[0].as.object) == ZY_OBJ_CELL);
    assert(kind_of(zy_closure_new(heap, &fn, first_local, 1, locals, NULL)) ==
           ZY_OBJ_CALLABLE);

    zy_heap_destroy(heap);
    assert(counter.live == 0);
}

static void test_out_of_memory(void)
{
    Counter counter = {0};
    ZyHeap *heap = new_heap(&counter);

    counter.fail_at = counter.calls + 1;
    assert(zy_cell_new(heap, whole(1)) == NULL);
    ZyValue locals[] = {object(zy_cell_new(heap, whole(1)))};
    counter.fail_at = counter.calls + 1;
    assert(zy_closure_new(heap, &fn, first_local, 1, locals, NULL) == NULL);

    ZyGcObject *empty = zy_closure_new(heap, &fn, NULL, 0, NULL, NULL);
    assert(empty != NULL);
    assert(((ZyClosure *)zy_gc_data(empty))->cell_count == 0);

    zy_heap_destroy(heap);
    assert(counter.live == 0);
}

static void test_size_overflow(void)
{
    Counter counter = {0};
    ZyHeap *heap = new_heap(&counter);
    ZyValue locals[] = {object(zy_cell_new(heap, whole(1)))};

    /* Without the check the first size wraps around to a small one. */
    size_t max = (SIZE_MAX - sizeof(ZyClosure)) / sizeof(ZyGcObject *);
    const size_t counts[] = {max + 1, max + 2, SIZE_MAX / sizeof(ZyGcObject *) + 1,
                             SIZE_MAX};
    long calls = counter.calls;
    for (size_t i = 0; i < sizeof(counts) / sizeof(counts[0]); i++) {
        assert(zy_closure_new(heap, &fn, first_local, counts[i], locals, NULL) == NULL);
    }
    assert(counter.calls == calls && zy_heap_count(heap) == 1);

    zy_heap_destroy(heap);
    assert(counter.live == 0);
}

int main(void)
{
    test_outlives_the_outer_call();
    test_shared_variable();
    test_through_middle_function();
    test_recursive_closure_is_collected();
    test_object_kinds();
    test_out_of_memory();
    test_size_overflow();
    puts("closure: 7 tests passed");
    return 0;
}
