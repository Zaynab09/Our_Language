#ifndef ZYRON_FRAME_H
#define ZYRON_FRAME_H

#include <stddef.h>

/* shortcut: fixed recursion limit, make it growable if real programs hit it. */
#define ZY_FRAMES_MAX 1000

typedef struct {
    const char *name;
    size_t arity;       /* number of parameters */
    size_t local_count; /* all local slots, parameters included */
} ZyFunction;

/* Operand stack during a call:
 *
 *   ... | callee | arg 0 | arg 1 | other locals | temporaries
 *                  ^ base = local slot 0
 *
 * ip and base are offsets, not pointers: the operand stack may be moved. */
typedef struct {
    const ZyFunction *function;
    size_t ip;
    size_t base;
} ZyCallFrame;

typedef struct {
    ZyCallFrame frames[ZY_FRAMES_MAX];
    size_t count;
} ZyCallStack;

typedef enum { ZY_CALL_OK, ZY_CALL_BAD_ARGC, ZY_CALL_TOO_DEEP } ZyCallStatus;

/* CALL. The callee and argc arguments are already below stack_top.
 * On success sets *stack_top past the locals; the VM must first make sure they
 * fit and fill the slots after the arguments with nil. On error changes nothing. */
ZyCallStatus zy_call_enter(ZyCallStack *calls, const ZyFunction *function,
                           size_t argc, size_t *stack_top);

/* RETURN. Removes the current frame and returns the index of the callee slot:
 * the VM stores the result there and sets its stack top right after it. */
size_t zy_call_leave(ZyCallStack *calls);

/* The running frame, or NULL when no function is active. */
ZyCallFrame *zy_call_current(ZyCallStack *calls);

#endif
