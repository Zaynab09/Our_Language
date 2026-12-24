#ifndef ZY_PRATT_H
#define ZY_PRATT_H
#include "lexer/lexer.h"
#include "ast.h"

typedef struct {
    const ZyAstNode *root;
    const char *error; /* First diagnostic, static storage; NULL on success. */
    ZySourceSpan span; /* Diagnostic location on failure. */
    ZyLexError lex_error;
} ZyParseResult;

/* Both entry points own their token stream. Keep source bytes and arena alive
 * while using the tree. On failure discard the arena's partial allocations. */
ZyParseResult zy_parse_expression(ZySource source, ZyAstArena *arena);
#endif
