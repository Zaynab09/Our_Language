#ifndef ZY_AST_H
#define ZY_AST_H

#include "zyron/source_span.h"

#include <stdbool.h>
#include <stddef.h>

/* The memory module owns the arena. Standalone tests provide the same
 * allocation interface and inject failures without linking the heap. */
#ifdef ZY_AST_WITH_MEMORY
#include "memory/arena.h"
#else
typedef struct ZyAstArena ZyAstArena;
void *zy_arena_alloc(ZyAstArena *arena, size_t bytes);
#endif

typedef struct ZyAstNode ZyAstNode;

typedef struct {
    const ZyAstNode *const *items;
    size_t count;
} ZyAstList;

typedef enum {
    ZY_AST_NAME, ZY_AST_LITERAL, ZY_AST_UNARY, ZY_AST_BINARY,
    ZY_AST_CALL, ZY_AST_ASSIGN, ZY_AST_EXPR_STMT, ZY_AST_BLOCK,
    ZY_AST_MODULE, ZY_AST_CYCLE, ZY_AST_FUNC, ZY_AST_EMIT,
    ZY_AST_STOP, ZY_AST_SKIP, ZY_AST_USE, ZY_AST_GIVE,
    ZY_AST_WHEN, ZY_AST_UNTIL, ZY_AST_NULL, ZY_AST_INDEX, ZY_AST_MEMBER,
    ZY_AST_BLUEPRINT, ZY_AST_LIST, ZY_AST_ATTEMPT, ZY_AST_TRIGGER,
    ZY_AST_TUPLE, ZY_AST_MAP, ZY_AST_SET, ZY_AST_SLICE
} ZyAstKind;

/* A single token is identified by its exact span. The parser marks the
 * two-token operator explicitly and preserves the whole spelling in op. */
typedef enum {
    ZY_AST_OP_TOKEN = 0,
    ZY_AST_OP_NOT_WITHIN
} ZyAstBinaryOp;

/* LITERAL, STOP, SKIP and ZY_AST_NULL only use kind and span.
 * The null statement does nothing. The value nil is a LITERAL.
 * Parameters are NAME nodes and bodies are BLOCKs. A NAME span always
 * covers just the identifier, even in "x: whole". Parameter annotations
 * follow that span and belong to the enclosing FUNC. Both type_name
 * fields cover the type token without the colon. In vector[T] the separate
 * element_type span covers T. Absent annotations and arguments are {0}.
 * Resolve the spelling with zy_type_from_name during semantic analysis.
 * Only a block or module can have an empty span. The parser supplies the
 * file's actual [0, source_length) as the MODULE span. Containment then
 * checks the entire tree against the source without traversing it again. */
typedef struct {
    ZyAstKind kind;
    ZySourceSpan span;
    union {
        struct { ZySourceSpan type_name, element_type; } name; /* only for FUNC parameters */
        /* For "await f() + x", op covers "await" and operand is the CALL
         * for f(). The UNARY node is the left child of the BINARY '+'. */
        struct { ZySourceSpan op; const ZyAstNode *operand; } unary;
        struct {
            ZySourceSpan op;
            const ZyAstNode *left, *right;
            ZyAstBinaryOp code;
        } binary;
        struct { const ZyAstNode *callee; ZyAstList args; } call;
        struct { const ZyAstNode *object, *index; } index;
        /* Missing slice bounds and step are NULL. */
        struct { const ZyAstNode *object, *start, *stop, *step; } slice;
        struct { const ZyAstNode *object; ZySourceSpan name; } member;  /* name excludes '.' */
        struct {
            const ZyAstNode *target, *value;       /* NAME, INDEX or MEMBER = expr */
            bool is_sealed;
            ZySourceSpan type_name;               /* annotations and seal require a NAME */
            /* For INDEX and MEMBER updates use the full arithmetic assignment
             * token, including '='. Leave {0} for ordinary assignment. Evaluate
             * target once, then combine the old value with the original RHS.
             * Simple names keep the parser's existing ASSIGN + BINARY form. */
            ZySourceSpan compound_op;
            ZySourceSpan element_type;            /* T in vector[T] */
        } assign;
        /* EXPR_STMT, EMIT, GIVE and TRIGGER require one expression. */
        struct { const ZyAstNode *expr; } single;
        /* BLOCK and MODULE hold statements. Collection literals hold
         * expressions in order, alternating key and value for MAP. */
        ZyAstList children;
        struct {
            const ZyAstNode *condition, *body;
            /* Each maybe is a WHEN with only condition and body, in source
             * order. Its span starts at maybe. Nested tests go in body. */
            ZyAstList maybe;
            const ZyAstNode *else_body;           /* optional BLOCK */
        } when;
        /* Test the original condition before each iteration, looping while false. */
        struct { const ZyAstNode *condition, *body; } until;
        /* ATTEMPT requires a body and at least one of rescue and ensure.
         * Each present child is a BLOCK inside the statement, in source
         * order without overlap. Use NULL for an omitted block. */
        struct { const ZyAstNode *body, *rescue, *ensure; } attempt;
        struct { ZySourceSpan name; const ZyAstNode *source, *body; } cycle;
        struct {
            ZySourceSpan name;
            ZyAstList params;
            const ZyAstNode *body;
            bool is_async; /* True for "async func", whose span starts at async. */
        } func;
        /* The optional meta=NAME follows the bases and is never a base.
         * The BLOCK contains FUNC methods (explicit first parameter this)
         * and ordinary statements such as ASSIGN for class attributes. */
        struct {
            ZySourceSpan name;
            ZyAstList bases;                   /* ordered NAMEs */
            const ZyAstNode *body;             /* BLOCK */
            const ZyAstNode *meta;             /* plain NAME or NULL */
        } blueprint;
        ZySourceSpan module_name;                 /* USE */
    } as;
} ZyAstSpec;

typedef enum { ZY_AST_OK, ZY_AST_OOM, ZY_AST_BAD_INPUT } ZyAstStatus;

/* Start with a zero-initialized spec. Optional fields are absent and
 * both is_sealed and is_async default to false. Pass live children
 * previously built in this arena. The spec and its arrays are copied
 * on success. An empty list may use NULL. Malformed
 * fields or impossible list sizes give BAD_INPUT, allocation failure gives
 * OOM. In both cases a valid out slot receives NULL and the parser must
 * abandon the module. Keep the arena and source alive through analysis,
 * code generation and diagnostics. Reset or destroy the whole arena once
 * no reader needs the AST. */
ZyAstStatus zy_ast_make(ZyAstArena *arena, const ZyAstSpec *spec,
                        const ZyAstNode **out);

/* Borrow the immutable fields for a visitor, or get NULL for a NULL node. */
const ZyAstSpec *zy_ast_view(const ZyAstNode *node);

#endif
