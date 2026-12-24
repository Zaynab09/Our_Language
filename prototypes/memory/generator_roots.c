#include "generator_roots.h"

#include "zyron/value.h"

typedef struct {
    ZyObject header;
    ZyGenerator generator;
    ZyGcObject *frame;
} ZyManagedGenerator;

static void zy_trace_generator(const void *data, ZyVisit visit, void *context) {
    const ZyManagedGenerator *stream = data;
    if (stream->generator.state != ZY_GEN_CLOSED) {
        visit(stream->frame, context);
    }
}

ZyGcObject *zy_gc_generator_new(ZyHeap *heap, ZyGeneratorStep step, ZyGcObject *frame) {
    if (!step) {
        return NULL;
    }
    ZyGcObject *handle = zy_heap_alloc(heap, sizeof(ZyManagedGenerator),
                                       zy_trace_generator, NULL);
    if (handle) {
        ZyManagedGenerator *stream = zy_gc_data(handle);
        *stream = (ZyManagedGenerator){
            .header.kind = ZY_OBJ_STREAM,
            .generator = zy_generator_create(step, zy_gc_data(frame)),
            .frame = frame
        };
    }
    return handle;
}

ZyIterResult zy_gc_generator_next(ZyGcObject *handle) {
    ZyManagedGenerator *stream = zy_gc_data(handle);
    if (!stream) {
        return (ZyIterResult){ZY_ITER_ERROR, NULL};
    }
    return zy_generator_next(&stream->generator);
}
