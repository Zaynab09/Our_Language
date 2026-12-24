#ifndef ZY_GENERATOR_H
#define ZY_GENERATOR_H

#include "zyron/iter_status.h"
#include <stddef.h>

/* item is borrowed and meaningful only for OK; NULL is a valid item. */
typedef struct {
    ZyIterStatus status;
    const void *item;
} ZyIterResult;

typedef enum {
    ZY_GEN_CLOSED = 0,
    ZY_GEN_CREATED,
    ZY_GEN_RUNNING,
    ZY_GEN_SUSPENDED
} ZyGeneratorState;

/* The frame owns the body's continuation and locals. Return once per yield. */
typedef ZyIterResult (*ZyGeneratorStep)(void *frame);

typedef struct {
    ZyGeneratorState state;
    ZyGeneratorStep step;
    void *frame;
    ZyIterStatus terminal;
} ZyGenerator;

/* Single consumer. Borrow a distinct frame per live generator. Do not copy
 * a live generator or modify its fields. NULL frame is valid for a body
 * that needs no context. The caller owns the frame and emitted storage. */
ZyGenerator zy_generator_create(ZyGeneratorStep step, void *frame);
ZyIterResult zy_generator_next(ZyGenerator *generator);

/* Save the continuation first, then return zy_generator_emit(item) from
 * the step. Never emit a pointer to a step-local automatic variable.
 * Consume borrowed items before resuming or destroying the frame. */
ZyIterResult zy_generator_emit(const void *item);

#endif
