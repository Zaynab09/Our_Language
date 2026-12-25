#ifndef ZY_MEMORY_GENERATOR_ROOTS_H
#define ZY_MEMORY_GENERATOR_ROOTS_H

#include "zyron/generator.h"

/* Register the stable ZyGeneratorStack descriptor as a GC source. The
 * runtime stream itself traces its suspended frame between calls to next. */
void zy_gc_trace_generator_stack(const void *source, ZyVisit visit, void *context);

#endif
