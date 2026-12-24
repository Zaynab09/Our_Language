#include "test.h"

typedef struct {
    ZyGcObject *edges[3];
} ZyNode;

static void zy_trace_node(const void *data, ZyVisit visit, void *context) {
    const ZyNode *node = data;
    for (size_t i = 0; i < 3; i++) {
        visit(node->edges[i], context);
    }
}

static ZyNode *zy_node(ZyGcObject *object) {
    return zy_gc_data(object);
}

static ZyGcObject *zy_new_node(ZyHeap *heap) {
    ZyGcObject *object = zy_heap_alloc(heap, sizeof(ZyNode), zy_trace_node, NULL);
    ZY_CHECK(object);
    *zy_node(object) = (ZyNode){0};
    return object;
}

static void zy_expect_sweep(ZyHeap *heap, size_t expected) {
    size_t before = zy_heap_count(heap);
    size_t freed = SIZE_MAX;
    ZY_CHECK(zy_gc_collect(heap, &freed));
    ZY_CHECK(freed == expected && before == zy_heap_count(heap) + freed);
}

void zy_test_root_slots(void) {
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    ZY_CHECK(heap);
    ZyGcObject *slot = NULL;
    ZY_CHECK(!zy_gc_add_root(heap, NULL));
    ZY_CHECK(!zy_gc_add_source(heap, &slot, NULL));
    ZY_CHECK(zy_gc_add_root(heap, &slot));
    ZY_CHECK(zy_gc_add_root(heap, &slot));
    ZY_CHECK(!zy_gc_add_source(heap, &slot, zy_trace_node));
    zy_expect_sweep(heap, 0);
    slot = zy_new_node(heap);
    ZyGcObject *alias = slot;
    ZY_CHECK(zy_gc_add_root(heap, &alias));
    slot = zy_new_node(heap);
    zy_expect_sweep(heap, 0);
    ZY_CHECK(zy_gc_remove_root(heap, &slot));
    ZY_CHECK(!zy_gc_remove_root(heap, &slot));
    zy_expect_sweep(heap, 1);
    alias = NULL;
    zy_expect_sweep(heap, 1);
    zy_heap_destroy(heap);
}

void zy_test_cycles(void) {
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    ZyGcObject *a = zy_new_node(heap);
    ZyGcObject *b = zy_new_node(heap);
    ZyGcObject *c = zy_new_node(heap);
    zy_node(a)->edges[0] = b;
    zy_node(a)->edges[1] = b;
    zy_node(b)->edges[0] = a;
    zy_node(c)->edges[0] = c;
    ZY_CHECK(zy_gc_add_root(heap, &a));
    zy_expect_sweep(heap, 1);
    ZY_CHECK(zy_node(zy_node(a)->edges[0])->edges[0] == a);
    zy_expect_sweep(heap, 0);
    ZY_CHECK(zy_gc_remove_root(heap, &a));
    zy_expect_sweep(heap, 2);
    zy_heap_destroy(heap);
}

typedef struct {
    ZyGcObject **stack;
    size_t depth;
    ZyGcObject *task;
    ZyGcObject *module;
    ZyGcObject *fault;
} ZyTestRuntime;

static void zy_trace_runtime(const void *data, ZyVisit visit, void *context) {
    const ZyTestRuntime *vm = data;
    for (size_t i = 0; i < vm->depth; i++) {
        visit(vm->stack[i], context);
    }
    visit(vm->task, context);
    visit(vm->module, context);
    visit(vm->fault, context);
}

void zy_test_runtime_roots(void) {
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    ZyGcObject *frame = zy_new_node(heap);
    ZyGcObject *cell = zy_new_node(heap);
    zy_node(frame)->edges[0] = cell;
    ZyGcObject *initial[] = {frame};
    ZyTestRuntime vm = {.stack = initial, .depth = 1, .module = zy_new_node(heap)};
    ZY_CHECK(zy_gc_add_source(heap, &vm, zy_trace_runtime));
    zy_expect_sweep(heap, 0);

    /* Suspension moves ownership of the frame from stack to task. */
    vm.task = zy_new_node(heap);
    zy_node(vm.task)->edges[0] = frame;
    ZyGcObject *moved[] = {zy_new_node(heap), zy_new_node(heap)};
    vm.stack = moved;
    vm.fault = zy_new_node(heap);
    zy_expect_sweep(heap, 1); /* Second slot is outside the active stack. */
    ZY_CHECK(zy_node(frame)->edges[0] == cell);
    vm.task = NULL;
    zy_expect_sweep(heap, 3); /* Task, frame and captured cell. */
    ZY_CHECK(zy_gc_remove_root(heap, &vm));
    zy_expect_sweep(heap, 3);
    zy_heap_destroy(heap);
}

void zy_test_foreign_edge(void) {
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    ZyHeap *other = zy_heap_create(zy_default_allocator());
    ZyGcObject *foreign = zy_new_node(other);
    ZY_CHECK(!zy_gc_add_root(heap, &foreign));
    ZyGcObject *parent = zy_new_node(heap);
    ZY_CHECK(zy_gc_add_root(heap, &parent));
    zy_node(parent)->edges[0] = zy_new_node(heap);
    zy_node(parent)->edges[1] = foreign;
    zy_new_node(heap);
    size_t freed = SIZE_MAX;
    ZY_CHECK(!zy_gc_collect(heap, &freed) && freed == 0);
    ZY_CHECK(zy_heap_count(heap) == 3);
    zy_node(parent)->edges[1] = NULL;
    zy_expect_sweep(heap, 1);
    zy_expect_sweep(other, 1);
    zy_heap_destroy(other);
    zy_heap_destroy(heap);
}

static void zy_try_reentry(const void *data, ZyVisit visit, void *context) {
    (void)visit;
    (void)context;
    ZyHeap *const *slot = data;
    ZY_CHECK(!zy_gc_collect(*slot, NULL));
    ZY_CHECK(!zy_heap_alloc(*slot, 1, NULL, NULL));
    ZY_CHECK(!zy_gc_remove_root(*slot, data));
    ZY_CHECK(!zy_gc_add_source(*slot, data, zy_try_reentry));
    zy_heap_destroy(*slot);
}

void zy_test_reentry(void) {
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    ZY_CHECK(zy_gc_add_source(heap, &heap, zy_try_reentry));
    zy_new_node(heap);
    zy_expect_sweep(heap, 1);
    ZY_CHECK(zy_gc_remove_root(heap, &heap));
    zy_heap_destroy(heap);
}

void zy_test_deep_graph(void) {
    const size_t length = 100000;
    ZyTracker tracker = {0};
    ZyHeap *heap = zy_heap_create(zy_test_allocator(&tracker));
    ZyGcObject *head = NULL;
    ZY_CHECK(zy_gc_add_root(heap, &head));
    for (size_t i = 0; i < length; i++) {
        ZyGcObject *node = zy_new_node(heap);
        zy_node(node)->edges[0] = head;
        head = node;
    }
    tracker.fail = true;
    size_t calls = tracker.calls;
    zy_expect_sweep(heap, 0);
    head = NULL;
    zy_expect_sweep(heap, length);
    ZY_CHECK(tracker.calls == calls);
    zy_heap_destroy(heap);
    ZY_CHECK(tracker.live == 0);
}

typedef struct {
    ZyNode node;
    unsigned bit;
    unsigned *survivors;
} ZyObservedNode;

static void zy_record_drop(void *data, ZyAllocator allocator) {
    (void)allocator;
    ZyObservedNode *record = data;
    *record->survivors &= ~record->bit;
}

/* Independent oracle: transitive closure using three bit sets. */
void zy_test_graph_oracle(void) {
    for (unsigned graph = 0; graph < 512; graph++) {
        unsigned reach[3];
        for (unsigned i = 0; i < 3; i++) {
            reach[i] = (1u << i) | ((graph >> (3 * i)) & 7u);
        }
        for (unsigned k = 0; k < 3; k++) {
            for (unsigned i = 0; i < 3; i++) {
                if (reach[i] & (1u << k)) {
                    reach[i] |= reach[k];
                }
            }
        }
        for (unsigned roots = 0; roots < 8; roots++) {
            ZyHeap *heap = zy_heap_create(zy_default_allocator());
            ZyGcObject *nodes[3];
            unsigned survivors = 7u;
            for (unsigned i = 0; i < 3; i++) {
                nodes[i] = zy_heap_alloc(heap, sizeof(ZyObservedNode),
                                         zy_trace_node, zy_record_drop);
                ZY_CHECK(nodes[i]);
                ZyObservedNode *record = zy_gc_data(nodes[i]);
                *record = (ZyObservedNode){.bit = 1u << i, .survivors = &survivors};
            }
            unsigned live = 0;
            for (unsigned i = 0; i < 3; i++) {
                for (unsigned j = 0; j < 3; j++) {
                    if (graph & (1u << (3 * i + j))) {
                        zy_node(nodes[i])->edges[j] = nodes[j];
                    }
                }
                if (roots & (1u << i)) {
                    ZY_CHECK(zy_gc_add_root(heap, &nodes[i]));
                    live |= reach[i];
                }
            }
            size_t dead = 0;
            for (unsigned i = 0; i < 3; i++) {
                if (!(live & (1u << i))) {
                    dead++;
                }
            }
            zy_expect_sweep(heap, dead);
            ZY_CHECK(survivors == live);
            zy_expect_sweep(heap, 0);
            zy_heap_destroy(heap);
            ZY_CHECK(survivors == 0);
        }
    }
}
