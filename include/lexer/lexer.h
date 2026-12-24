#ifndef ZY_LEXER_H
#define ZY_LEXER_H

#include <stddef.h>
#include <stdint.h>

/* Half-open byte range. Not the ZYRON `span` type, see collections/span.h. */
typedef struct {
    uint32_t file_id;
    size_t begin, end;
} ZySourceSpan;

typedef enum {
    ZY_T_NAME, ZY_T_WHOLE, ZY_T_REAL, ZY_T_TEXT, ZY_T_RUNE, ZY_T_KEYWORD,
    ZY_T_OPERATOR, ZY_T_DELIMITER, ZY_T_NEWLINE, ZY_T_INDENT,
    ZY_T_DEDENT, ZY_T_EOF, ZY_T_INVALID
} ZyTokenKind;

/* Exact spelling of a KEYWORD, OPERATOR or DELIMITER; NONE for other kinds. */
typedef enum {
    ZY_C_NONE = 0,
    /* Keywords */
    ZY_KW_WHEN, ZY_KW_MAYBE, ZY_KW_ELSE, ZY_KW_CYCLE, ZY_KW_UNTIL,
    ZY_KW_WITHIN, ZY_KW_STOP, ZY_KW_SKIP, ZY_KW_NULL, ZY_KW_FUNC, ZY_KW_GIVE,
    ZY_KW_EMIT, ZY_KW_TRUE, ZY_KW_FALSE, ZY_KW_NIL, ZY_KW_AND, ZY_KW_OR,
    ZY_KW_NOT, ZY_KW_USE, ZY_KW_BLUEPRINT, ZY_KW_THIS, ZY_KW_ATTEMPT,
    ZY_KW_RESCUE, ZY_KW_ENSURE, ZY_KW_TRIGGER, ZY_KW_SEAL, ZY_KW_ASYNC,
    ZY_KW_AWAIT, ZY_KW_SHL, ZY_KW_SHR,
    /* Operators */
    ZY_OP_PLUS,          /* +   */
    ZY_OP_MINUS,         /* -   */
    ZY_OP_STAR,          /* *   */
    ZY_OP_SLASH,         /* /   */
    ZY_OP_FLOOR,         /* //  */
    ZY_OP_PERCENT,       /* %   */
    ZY_OP_POWER,         /* **  */
    ZY_OP_EQ,            /* ==  */
    ZY_OP_NE,            /* !=  */
    ZY_OP_GT,            /* >   */
    ZY_OP_LT,            /* <   */
    ZY_OP_GE,            /* >=  */
    ZY_OP_LE,            /* <=  */
    ZY_OP_ASSIGN,        /* =   */
    ZY_OP_PLUS_ASSIGN,   /* +=  */
    ZY_OP_MINUS_ASSIGN,  /* -=  */
    ZY_OP_STAR_ASSIGN,   /* *=  */
    ZY_OP_SLASH_ASSIGN,  /* /=  */
    ZY_OP_FLOOR_ASSIGN,  /* //= */
    ZY_OP_PERCENT_ASSIGN,/* %=  */
    ZY_OP_POWER_ASSIGN,  /* **= */
    ZY_OP_BIT_AND,       /* &   */
    ZY_OP_BIT_OR,        /* |   */
    ZY_OP_BIT_XOR,       /* ^   */
    ZY_OP_BIT_NOT,       /* ~   */
    ZY_OP_NIL_OR,        /* ??  */
    ZY_OP_NIL_ASSIGN,    /* ??= */
    ZY_OP_NIL_DOT,       /* ?.  */
    ZY_OP_DOT,           /* .   */
    ZY_OP_ARROW,         /* ->  */
    /* Delimiters */
    ZY_D_LPAREN, ZY_D_RPAREN, ZY_D_LBRACKET, ZY_D_RBRACKET,
    ZY_D_LBRACE, ZY_D_RBRACE, ZY_D_COMMA, ZY_D_COLON
} ZyTokenCode;

/* Reason of an INVALID token; NONE for other kinds. */
typedef enum {
    ZY_LEX_ERR_NONE = 0,
    ZY_LEX_ERR_BAD_CHAR,          /* unknown byte, or a run of non-ASCII bytes */
    ZY_LEX_ERR_BAD_NUMBER,        /* 12abc, 1e, 1_000: span is the whole word */
    ZY_LEX_ERR_OPEN_TEXT,         /* no closing " before end of line or file */
    ZY_LEX_ERR_BAD_RUNE,          /* closed, but not exactly one character */
    ZY_LEX_ERR_OPEN_RUNE,         /* no closing ' before end of line or file */
    ZY_LEX_ERR_OPEN_COMMENT,      /* >>> without <<<: span reaches end of file */
    ZY_LEX_ERR_STRAY_COMMENT_END, /* <<< outside a comment */
    ZY_LEX_ERR_TAB_INDENT,        /* tab in the indentation of a code line */
    ZY_LEX_ERR_BAD_INDENT         /* not +4 spaces, or dedent to an unknown level */
} ZyLexError;

typedef struct {
    ZyTokenKind kind;
    ZyTokenCode code;
    ZyLexError error;
    ZySourceSpan span;
} ZyToken;

/* bytes may be NULL only when length is 0. The caller owns the bytes and keeps
 * them alive while any span is in use. No terminating zero is needed. */
typedef struct {
    const char *bytes;
    size_t length;
    uint32_t file_id;
} ZySource;

typedef struct ZyTokenStream ZyTokenStream;
typedef enum { ZY_LEX_READY, ZY_LEX_BAD_ARGUMENT, ZY_LEX_OOM } ZyLexStatus;

/*
 * Tokenizes the whole source up front; later calls never allocate. Bad lexemes
 * become INVALID tokens and do not fail the open. On failure *out is NULL.
 *
 * Layout rules:
 * - A line holding only spaces, tabs or comments yields no tokens.
 * - The first token of a line, INVALID included, is preceded by INDENT/DEDENT.
 *   Width is the number of leading spaces, before any >>> comment.
 *   Wider than the current level: one INDENT spanning the leading spaces.
 *   Unless it is exactly +4, INVALID(BAD_INDENT) with that span comes first.
 *   Narrower: one empty DEDENT per closed level, at the first token. If the
 *   width matches no open level, every deeper level is closed, then
 *   INVALID(BAD_INDENT) spans the leading spaces, so it begins before the
 *   DEDENT tokens that precede it.
 * - A tab in the indentation: INVALID(TAB_INDENT) spans the whole indentation
 *   and the level stays unchanged.
 * - Every line with tokens ends in one NEWLINE spanning \n or \r\n. Line breaks
 *   inside a >>> comment do not end the line.
 * - Between ( [ { and its closer no NEWLINE, INDENT or DEDENT is produced.
 *   Any closer lowers the depth; pairing is checked by the Parser. An
 *   unmatched closer at depth 0 is an ordinary DELIMITER.
 * - At end of input: NEWLINE if tokens were produced since the last NEWLINE (so
 *   also after an unclosed bracket, with or without a final line break), one
 *   DEDENT per open level, EOF; all empty, at length.
 *
 * Lexemes:
 * - Longest match. >>> (block comment, not nested) before >> (to end of line).
 * - Names: [A-Za-z_][A-Za-z0-9_]*, case-sensitive.
 * - WHOLE: digits. REAL: digits "." digits, optional exponent e[+-]digits; an
 *   exponent alone also makes REAL. "1." is WHOLE then DOT. No sign. The
 *   exponent sign is optional; "e" is lower case.
 * - TEXT "..." and RUNE '...' stay on one line; spans include the quotes. A
 *   backslash protects the next byte; escapes are decoded by later stages. A
 *   rune holds one valid UTF-8 character or a backslash and one ASCII character.
 *   OPEN_* spans stop before the line break.
 * - A UTF-8 byte order mark at offset 0 is skipped and is not indentation.
 * - A \r not followed by \n is BAD_CHAR outside quotes and comments.
 * - Invalid UTF-8 inside TEXT is not checked here; the stage that decodes
 *   escapes must reject it.
 *
 * Notes for the Parser: an unclosed bracket removes the layout tokens of the
 * rest of the file, so report the opener and stop. A tab-indented block has no
 * INDENT, only INVALID on each line, so avoid follow-up errors.
 */
ZyLexStatus zy_tokens_open(ZySource source, ZyTokenStream **out);
/* Looking past the end returns EOF. The stream must not be NULL. */
ZyToken zy_tokens_peek(const ZyTokenStream *stream, size_t ahead);
/* Returns the current token and moves on; stays on EOF. */
ZyToken zy_tokens_advance(ZyTokenStream *stream);
void zy_tokens_close(ZyTokenStream *stream); /* NULL is allowed */

#endif
