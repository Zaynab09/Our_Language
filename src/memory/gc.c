#include "internal.h"

static void zy_trace_slot(const void *address, ZyVisit visit, void *context) {
    ZyGcObject *const *slot = address;
    visit(*slot, context);
}

bool zy_gc_add_root(ZyHeap *heap, ZyGcObject **slot) {
    if (!heap || heap->busy || !slot || (*slot && (*slot)->owner != heap)) {
        return false;
    }
    return zy_gc_add_source(heap, slot, zy_trace_slot);
}

bool zy_gc_add_source(ZyHeap *heap, const void *source, ZyTrace trace) {
    if (!heap || heap->busy || !source || !trace) {
        return false;
    }
    for (ZyRoot *root = heap->roots; root; root = root->next) {
        if (root->address == source) {
            return root->trace == trace;
        }
    }
    ZyRoot *root = zy_alloc(heap->allocator, sizeof(*root));
    if (!root) {
        return false;
    }
    *root = (ZyRoot){source, trace, heap->roots};
    heap->roots = root;
    return true;
}

bool zy_gc_remove_root(ZyHeap *heap, const void *address) {
    if (!heap || heap->busy || !address) {
        return false;
    }
    for (ZyRoot **link = &heap->roots; *link; link = &(*link)->next) {
        ZyRoot *root = *link;
        if (root->address == address) {
            *link = root->next;
            zy_free(heap->allocator, root);
            return true;
        }
    }
    return false;
}

typedef struct {
    ZyHeap *heap;
    ZyGcObject *pending;
    bool valid;
} ZyMarkState;

/* Link each object at most once. Marking needs neither recursion nor malloc. */
static void zy_mark(ZyGcObject *object, void *context) {
    ZyMarkState *state = context;
    if (!object || !state->valid) {
        return;
    }
    if (object->owner != state->heap) {
        state->valid = false;
        return;
    }
    if (!object->marked) {
        object->marked = true;
        object->pending = state->pending;
        state->pending = object;
    }
}

static bool zy_mark_reachable(ZyHeap *heap) {
    ZyMarkState state = {.heap = heap, .valid = true};
    for (ZyRoot *root = heap->roots; root && state.valid; root = root->next) {
        root->trace(root->address, zy_mark, &state);
    }
    while (state.pending && state.valid) {
        ZyGcObject *object = state.pending;
        state.pending = object->pending;
        object->pending = NULL;
        if (object->trace) {
            object->trace(zy_gc_data(object), zy_mark, &state);
        }
    }
    return state.valid;
}

bool zy_gc_collect(ZyHeap *heap, size_t *reclaimed) {
    if (reclaimed) {
        *reclaimed = 0;
    }
    if (!heap || heap->busy) {
        return false;
    }
    heap->busy = true;
    size_t before = heap->count;
    bool valid = zy_mark_reachable(heap);

    /* An incomplete mark must keep every object and discard partial marks. */
    ZyGcObject **link = &heap->objects;
    while (*link) {
        ZyGcObject *object = *link;
        if (!valid || object->marked) {
            object->marked = false;
            object->pending = NULL;
            link = &object->next;
        } else {
            *link = object->next;
            zy_heap_release_object(heap, object);
        }
    }
    heap->busy = false;
    if (reclaimed) {
        *reclaimed = before - heap->count;
    }
    return valid;
}
