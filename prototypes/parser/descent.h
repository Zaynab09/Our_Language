#ifndef ZY_PROTOTYPE_DESCENT_H
#define ZY_PROTOTYPE_DESCENT_H
#include "pratt.h"

typedef enum {
    ZY_PROGRAM, ZY_BLOCK, ZY_BIND, ZY_EXPR_STMT, ZY_FUNC, ZY_GIVE,
    ZY_WHEN, ZY_MAYBE, ZY_ELSE, ZY_CYCLE, ZY_UNTIL, ZY_STOP, ZY_SKIP,
    ZY_EMIT, ZY_NULL
} ZyStmtKind;

/* Prototype tree. A block owns its ordered first/next chain of statements.
 * A when owns its alternatives via branch. Parameters borrow NAME,COMMA,NAME
 * tokens; parameter_count counts names. Keep input and workspace alive. */
typedef struct ZyStmt {
    ZyStmtKind kind;
    const char *name;
    const ZyExprToken *parameters;
    size_t parameter_count;
    const ZyExprNode *expr;
    struct ZyStmt *body, *first, *next, *branch;
} ZyStmt;

typedef struct {
    ZyStmt statements[256];
    ZyExprNode expressions[512];
} ZyProgramStorage;

typedef struct {
    const ZyStmt *root;
    const char *error;
    size_t index;
    ZyExprStatus expression_status;
} ZyProgramResult;

/* tokens must include explicit EOF. Reports first error; no partial root. */
ZyProgramResult zy_parse_program(const ZyExprToken *tokens, size_t count,
                                 ZyProgramStorage *storage);
#endif
