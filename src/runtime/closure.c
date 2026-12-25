#include "zyron/closure.h"

#include <assert.h>
#include <stdint.h>

static void trace_cell(const void *data, ZyVisit visit, void *context)
{
    const ZyCell *cell = data;
    if (cell->value.tag == ZY_VALUE_OBJECT) {
        visit(cell->value.as.object, context);
    }
}

static void trace_closure(const void *data, ZyVisit visit, void *context)
{
    const ZyClosure *closure = data;
    for (size_t i = 0; i < closure->cell_count; i++) {
        visit(closure->cells[i], context);
    }
}

ZyGcObject *zy_cell_new(ZyHeap *heap, ZyValue value)
{
    ZyGcObject *object = zy_heap_alloc(heap, sizeof(ZyCell), trace_cell, NULL);
    if (object != NULL) {
        *(ZyCell *)zy_gc_data(object) = (ZyCell){{ZY_OBJ_CELL}, value};
    }
    return object;
}

ZyGcObject *zy_closure_new(ZyHeap *heap, const ZyFunction *function,
                           const ZyCapture *captures, size_t capture_count,
                           const ZyValue *locals, const ZyClosure *enclosing)
{
    if (capture_count > (SIZE_MAX - sizeof(ZyClosure)) / sizeof(ZyGcObject *)) {
        return NULL;
    }
    size_t size = sizeof(ZyClosure) + capture_count * sizeof(ZyGcObject *);
    ZyGcObject *object = zy_heap_alloc(heap, size, trace_closure, NULL);
    if (object == NULL) {
        return NULL;
    }

    ZyClosure *closure = zy_gc_data(object);
    closure->header.kind = ZY_OBJ_CALLABLE;
    closure->function = function;
    closure->cell_count = capture_count;
    for (size_t i = 0; i < capture_count; i++) {
        size_t index = (size_t)captures[i].index;
        if (captures[i].from_local) {
            assert(locals[index].tag == ZY_VALUE_OBJECT);
            closure->cells[i] = locals[index].as.object;
        } else {
            assert(enclosing != NULL && index < enclosing->cell_count);
            closure->cells[i] = enclosing->cells[index];
        }
    }
    return object;
}
