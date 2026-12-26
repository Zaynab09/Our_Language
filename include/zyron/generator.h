#ifndef ZYRON_GENERATOR_H
#define ZYRON_GENERATOR_H

#include "zyron/frame.h"
#include "zyron/iterator.h"

/* Borrowed execution stack, shared with the host. The host may replace values
 * and capacity together. It roots live stack values and the running stream
 * across collections. This descriptor and function metadata outlive the stream. */
typedef struct {
    ZyCallStack *calls;
    ZyValue *values;
    size_t top;
    size_t capacity;
} ZyGeneratorStack;

/* Execute the current frame up to emit, return or failure. For emit, advance
 * ip, pop the emitted value into *item and return OK. Leave the stream frame
 * active on return; nested calls must be balanced before reporting OK/DONE. */
typedef ZyIterStatus (*ZyGeneratorRun)(ZyGeneratorStack *stack, ZyValue *item);

/* The stack ends in callee, then argc arguments. On success replace that
 * segment with a suspended call owned by *out (no stack result is pushed).
 * On failure leave the caller's active stack and *out untouched. */
ZyIterStatus zy_stream_create(ZyHeap *heap, ZyGeneratorStack *stack,
                              const ZyFunction *function, size_t argc,
                              ZyGeneratorRun run, ZyValue *out);

#endif
