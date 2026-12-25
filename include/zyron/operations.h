#ifndef ZYRON_OPERATIONS_H
#define ZYRON_OPERATIONS_H

#include "zyron/value.h"

/* and, or, ?? need jumps in the bytecode, so they are not listed here. */
typedef enum {
    ZY_BINARY_ADD, ZY_BINARY_SUB, ZY_BINARY_MUL, ZY_BINARY_DIV,
    ZY_BINARY_FLOOR, ZY_BINARY_MOD, ZY_BINARY_POW,
    ZY_BINARY_AND, ZY_BINARY_OR, ZY_BINARY_XOR, ZY_BINARY_SHL, ZY_BINARY_SHR,
    ZY_BINARY_EQ, ZY_BINARY_NE,
    ZY_BINARY_LT, ZY_BINARY_LE, ZY_BINARY_GT, ZY_BINARY_GE
} ZyBinary;

typedef enum {
    ZY_UNARY_PLUS, ZY_UNARY_MINUS, ZY_UNARY_INVERT, ZY_UNARY_NOT
} ZyUnary;

/* Only text + text allocates, so heap may be NULL for other operands.
 * Keep operands reachable until the call returns. */
ZyValueStatus zy_value_binary(ZyHeap *heap, ZyBinary op, ZyValue a, ZyValue b, ZyValue *out);
ZyValueStatus zy_value_unary(ZyUnary op, ZyValue value, ZyValue *out);

#endif
