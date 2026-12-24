#include "generator_roots.h"
#include "runtime_roots.h"

void zy_gc_trace_generator_stack(const void *source, ZyVisit visit, void *context) {
    const ZyGeneratorStack *stack = source;
    ZyGcValueStack live = {.values = stack->values, .top = stack->top};
    zy_gc_trace_stack(&live, visit, context);
}
