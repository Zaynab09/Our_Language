#include "zyron/execution.h"
#include "descent.h"

#include <string.h>

/* The parser reports "invalid token" for all lexer failures, but also
 * preserves the cause and the byte range of the offending token. */
static const char *lex_error_message(ZyLexError reason)
{
    switch (reason) {
    case ZY_LEX_ERR_BAD_CHAR: return "invalid character";
    case ZY_LEX_ERR_BAD_NUMBER: return "invalid number";
    case ZY_LEX_ERR_OPEN_TEXT: return "unterminated text literal";
    case ZY_LEX_ERR_BAD_RUNE: return "expected one character in rune literal";
    case ZY_LEX_ERR_OPEN_RUNE: return "unterminated rune literal";
    case ZY_LEX_ERR_OPEN_COMMENT: return "unterminated block comment";
    case ZY_LEX_ERR_STRAY_COMMENT_END: return "unexpected end of block comment";
    case ZY_LEX_ERR_TAB_INDENT: return "tabs are not allowed in indentation";
    case ZY_LEX_ERR_BAD_INDENT: return "expected four spaces per indentation level";
    default: return "invalid token";
    }
}

const ZyAstNode *zy_parse_source(ZyAstArena *arena, const char *source,
                                 size_t length, ZyExecError *error)
{
    if (!arena || !source || length > ZY_EXEC_MAX_BYTES) {
        zy_exec_error(error, 0, "SyntaxError: missing or oversized input");
        return NULL;
    }
    /* A standalone module has one source. ID zero means unknown. */
    ZySource input = {.bytes = source, .length = length, .file_id = 1};
    ZyParseResult result = zy_parse_program(input, arena);
    if (result.root) return result.root;

    if (result.lex_error != ZY_LEX_ERR_NONE) {
        zy_exec_error(error, result.span.begin, "LexicalError: %s",
                      lex_error_message(result.lex_error));
    } else if (result.error && strcmp(result.error, "out of memory") == 0) {
        zy_exec_error(error, result.span.begin, "MemoryError: parsing source");
    } else {
        zy_exec_error(error, result.span.begin, "SyntaxError: %s",
                      result.error ? result.error : "invalid program");
    }
    return NULL;
}
