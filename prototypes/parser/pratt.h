#ifndef ZY_PROTOTYPE_PRATT_H
#define ZY_PROTOTYPE_PRATT_H

#include <stddef.h>

/* Fixtures for this expression prototype only. Text is a borrowed C string. */
typedef enum { ZY_ATOM, ZY_OPERATOR, ZY_OPEN, ZY_CLOSE, ZY_NAME, ZY_COMMA,
    ZY_KEYWORD, ZY_ASSIGN, ZY_COLON, ZY_NEWLINE, ZY_INDENT, ZY_DEDENT, ZY_EOF } ZyExprTokenKind;
typedef struct {
    ZyExprTokenKind kind;
    const char *text;
} ZyExprToken;

/* Atom: both children NULL. Prefix: right operand. Infix: both operands. */
typedef struct ZyExprNode {
    const char *text;
    const struct ZyExprNode *left, *right;
} ZyExprNode;

typedef enum {
    ZY_PARSE_OK, ZY_EXPECT_OPERAND, ZY_EXPECT_CLOSE, ZY_UNEXPECTED_TOKEN,
    ZY_CHAIN_UNSPECIFIED, ZY_TREE_FULL, ZY_DEPTH_LIMIT
} ZyExprStatus;

typedef struct {
    ZyExprStatus status;
    size_t index; /* Offending token; count denotes end of input. */
    const ZyExprNode *root;
    size_t nodes_used;
} ZyExprResult;

/* Parse one complete expression. Caller owns nodes and token strings.
 * A nonzero count/capacity requires a valid corresponding array.
 * On failure root is NULL and scratch nodes may be reused immediately. */
ZyExprResult zy_parse_expression(const ZyExprToken *tokens, size_t count,
                                 ZyExprNode *nodes, size_t capacity);

#endif
