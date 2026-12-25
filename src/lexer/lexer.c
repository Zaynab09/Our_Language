#include "lexer/lexer.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

struct ZyTokenStream {
    ZyToken *tokens;
    size_t count, capacity, current;
};

typedef struct {
    const char *bytes;
    size_t length, pos;
    uint32_t file_id;
    ZyTokenStream *stream;
    size_t *levels;                 /* open indentation widths; 0 is implicit */
    size_t level_count, level_capacity;
    size_t depth;                   /* open brackets */
    size_t indent_begin, indent_end; /* leading spaces and tabs of this line */
    bool indent_tab;
    bool at_line_start;             /* layout of this line is still pending */
    bool oom;
} Lexer;

typedef struct {
    const char *text;
    ZyTokenKind kind;
    ZyTokenCode code;
} Spelling;

static const Spelling keywords[] = {
#define KW(text, name) {text, ZY_T_KEYWORD, ZY_KW_##name}
    KW("when", WHEN), KW("maybe", MAYBE), KW("else", ELSE),
    KW("cycle", CYCLE), KW("until", UNTIL), KW("within", WITHIN),
    KW("stop", STOP), KW("skip", SKIP), KW("null", NULL), KW("func", FUNC),
    KW("give", GIVE), KW("emit", EMIT), KW("true", TRUE),
    KW("false", FALSE), KW("nil", NIL), KW("and", AND), KW("or", OR),
    KW("not", NOT), KW("use", USE), KW("blueprint", BLUEPRINT),
    KW("this", THIS), KW("attempt", ATTEMPT), KW("rescue", RESCUE),
    KW("ensure", ENSURE), KW("trigger", TRIGGER), KW("seal", SEAL),
    KW("async", ASYNC), KW("await", AWAIT), KW("shl", SHL), KW("shr", SHR),
#undef KW
};

/* Longer spellings come first, so the first match is the longest. */
static const Spelling symbols[] = {
#define OP(text, name) {text, ZY_T_OPERATOR, ZY_OP_##name}
#define DL(text, name) {text, ZY_T_DELIMITER, ZY_D_##name}
    OP("//=", FLOOR_ASSIGN), OP("**=", POWER_ASSIGN), OP("?\?=", NIL_ASSIGN),
    OP("//", FLOOR), OP("**", POWER), OP("==", EQ), OP("!=", NE),
    OP(">=", GE), OP("<=", LE), OP("+=", PLUS_ASSIGN),
    OP("-=", MINUS_ASSIGN), OP("*=", STAR_ASSIGN), OP("/=", SLASH_ASSIGN),
    OP("%=", PERCENT_ASSIGN), OP("??", NIL_OR), OP("?.", NIL_DOT),
    OP("->", ARROW),
    OP("+", PLUS), OP("-", MINUS), OP("*", STAR), OP("/", SLASH),
    OP("%", PERCENT), OP(">", GT), OP("<", LT), OP("=", ASSIGN),
    OP("&", BIT_AND), OP("|", BIT_OR), OP("^", BIT_XOR), OP("~", BIT_NOT),
    OP(".", DOT),
    DL("(", LPAREN), DL(")", RPAREN), DL("[", LBRACKET), DL("]", RBRACKET),
    DL("{", LBRACE), DL("}", RBRACE), DL(",", COMMA), DL(":", COLON),
#undef OP
#undef DL
};

/* Byte at pos + k, or -1 past the end. */
static int look(const Lexer *lx, size_t k) {
    if (k >= lx->length - lx->pos) return -1;
    return (unsigned char)lx->bytes[lx->pos + k];
}

static bool is_digit(int c) { return c >= '0' && c <= '9'; }

static bool is_name_start(int c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static bool is_name_char(int c) { return is_name_start(c) || is_digit(c); }

/* Length of the line break at pos + k: 0, 1 (\n) or 2 (\r\n). */
static size_t break_length(const Lexer *lx, size_t k) {
    if (look(lx, k) == '\n') return 1;
    if (look(lx, k) == '\r' && look(lx, k + 1) == '\n') return 2;
    return 0;
}

/* Returns the array, grown if it is full; NULL on failure (old one is kept). */
static void *reserve(void *items, size_t count, size_t *capacity, size_t size) {
    if (count < *capacity) return items;
    if (*capacity > SIZE_MAX / 2 / size) return NULL;
    size_t wanted = *capacity ? *capacity * 2 : 16;
    void *grown = realloc(items, wanted * size);
    if (grown) *capacity = wanted;
    return grown;
}

static void push(Lexer *lx, ZyTokenKind kind, ZyTokenCode code,
                 ZyLexError error, size_t begin, size_t end) {
    ZyTokenStream *s = lx->stream;
    if (lx->oom) return;
    ZyToken *tokens = reserve(s->tokens, s->count, &s->capacity, sizeof *tokens);
    if (!tokens) {
        lx->oom = true;
        return;
    }
    s->tokens = tokens;
    tokens[s->count++] =
        (ZyToken){kind, code, error, {lx->file_id, begin, end}};
}

static size_t current_level(const Lexer *lx) {
    return lx->level_count ? lx->levels[lx->level_count - 1] : 0;
}

/* INDENT, DEDENT and indentation errors before the first token of a line. */
static void layout(Lexer *lx, size_t token_begin) {
    size_t begin = lx->indent_begin, end = lx->indent_end;
    size_t width = end - begin;

    if (lx->indent_tab) {
        push(lx, ZY_T_INVALID, ZY_C_NONE, ZY_LEX_ERR_TAB_INDENT, begin, end);
    } else if (width > current_level(lx)) {
        if (width - current_level(lx) != 4)
            push(lx, ZY_T_INVALID, ZY_C_NONE, ZY_LEX_ERR_BAD_INDENT, begin, end);
        push(lx, ZY_T_INDENT, ZY_C_NONE, ZY_LEX_ERR_NONE, begin, end);
        size_t *levels = reserve(lx->levels, lx->level_count,
                                 &lx->level_capacity, sizeof *levels);
        if (!levels) {
            lx->oom = true;
            return;
        }
        lx->levels = levels;
        levels[lx->level_count++] = width;
    } else if (width < current_level(lx)) {
        while (width < current_level(lx)) {
            lx->level_count--;
            push(lx, ZY_T_DEDENT, ZY_C_NONE, ZY_LEX_ERR_NONE,
                 token_begin, token_begin);
        }
        if (width != current_level(lx))
            push(lx, ZY_T_INVALID, ZY_C_NONE, ZY_LEX_ERR_BAD_INDENT, begin, end);
    }
}

/* A token taken from the source text, as opposed to a layout token. */
static void emit(Lexer *lx, ZyTokenKind kind, ZyTokenCode code,
                 ZyLexError error, size_t begin, size_t end) {
    if (lx->at_line_start) {
        layout(lx, begin);
        lx->at_line_start = false;
    }
    push(lx, kind, code, error, begin, end);
}

static void emit_invalid(Lexer *lx, ZyLexError error, size_t begin) {
    emit(lx, ZY_T_INVALID, ZY_C_NONE, error, begin, lx->pos);
}

static void measure_indent(Lexer *lx) {
    lx->indent_begin = lx->pos;
    lx->indent_tab = false;
    while (look(lx, 0) == ' ' || look(lx, 0) == '\t') {
        if (look(lx, 0) == '\t') lx->indent_tab = true;
        lx->pos++;
    }
    lx->indent_end = lx->pos;
}

static void line_break(Lexer *lx, size_t size) {
    if (lx->depth == 0 && !lx->at_line_start) {
        push(lx, ZY_T_NEWLINE, ZY_C_NONE, ZY_LEX_ERR_NONE,
             lx->pos, lx->pos + size);
        lx->at_line_start = true;
    }
    lx->pos += size;
    if (lx->at_line_start) measure_indent(lx);
}

/* Line breaks inside a block comment do not end the line. */
static void block_comment(Lexer *lx) {
    size_t begin = lx->pos;
    lx->pos += 3;
    while (lx->pos < lx->length) {
        if (look(lx, 0) == '<' && look(lx, 1) == '<' && look(lx, 2) == '<') {
            lx->pos += 3;
            return;
        }
        lx->pos++;
    }
    emit_invalid(lx, ZY_LEX_ERR_OPEN_COMMENT, begin);
}

static void name(Lexer *lx) {
    size_t begin = lx->pos;
    while (is_name_char(look(lx, 0))) lx->pos++;
    size_t size = lx->pos - begin;
    for (size_t i = 0; i < sizeof keywords / sizeof *keywords; i++) {
        const Spelling *k = &keywords[i];
        if (strlen(k->text) == size &&
            memcmp(k->text, lx->bytes + begin, size) == 0) {
            emit(lx, k->kind, k->code, ZY_LEX_ERR_NONE, begin, lx->pos);
            return;
        }
    }
    emit(lx, ZY_T_NAME, ZY_C_NONE, ZY_LEX_ERR_NONE, begin, lx->pos);
}

static void digits(Lexer *lx) {
    while (is_digit(look(lx, 0))) lx->pos++;
}

static void number(Lexer *lx) {
    size_t begin = lx->pos;
    ZyTokenKind kind = ZY_T_WHOLE;
    digits(lx);
    if (look(lx, 0) == '.' && is_digit(look(lx, 1))) {
        kind = ZY_T_REAL;
        lx->pos++;
        digits(lx);
    }
    if (look(lx, 0) == 'e') {
        size_t sign = look(lx, 1) == '+' || look(lx, 1) == '-';
        if (is_digit(look(lx, 1 + sign))) {
            kind = ZY_T_REAL;
            lx->pos += 1 + sign;
            digits(lx);
        }
    }
    if (is_name_char(look(lx, 0))) {
        while (is_name_char(look(lx, 0))) lx->pos++;
        emit_invalid(lx, ZY_LEX_ERR_BAD_NUMBER, begin);
        return;
    }
    emit(lx, kind, ZY_C_NONE, ZY_LEX_ERR_NONE, begin, lx->pos);
}

/* Size of the single well-formed UTF-8 character at s, or 0. */
static size_t utf8_size(const unsigned char *s, size_t available) {
    unsigned char first = s[0], low = 0x80, high = 0xBF;
    size_t size;
    if (first < 0x80) return 1;
    if (first >= 0xC2 && first <= 0xDF) size = 2;
    else if (first >= 0xE0 && first <= 0xEF) size = 3;
    else if (first >= 0xF0 && first <= 0xF4) size = 4;
    else return 0;
    /* No overlong forms, surrogates or values above U+10FFFF. */
    if (first == 0xE0) low = 0xA0;
    if (first == 0xED) high = 0x9F;
    if (first == 0xF0) low = 0x90;
    if (first == 0xF4) high = 0x8F;
    if (size > available || s[1] < low || s[1] > high) return 0;
    for (size_t i = 2; i < size; i++)
        if (s[i] < 0x80 || s[i] > 0xBF) return 0;
    return size;
}

static bool is_one_rune(const char *content, size_t size) {
    const unsigned char *s = (const unsigned char *)content;
    if (size == 0) return false;
    if (s[0] == '\\') return size == 2 && s[1] < 0x80;
    return utf8_size(s, size) == size;
}

static void quoted(Lexer *lx) {
    size_t begin = lx->pos;
    int quote = look(lx, 0);
    lx->pos++;
    while (lx->pos < lx->length && !break_length(lx, 0)) {
        int c = look(lx, 0);
        if (c == quote) {
            lx->pos++;
            if (quote == '"')
                emit(lx, ZY_T_TEXT, ZY_C_NONE, ZY_LEX_ERR_NONE, begin, lx->pos);
            else if (is_one_rune(lx->bytes + begin + 1, lx->pos - begin - 2))
                emit(lx, ZY_T_RUNE, ZY_C_NONE, ZY_LEX_ERR_NONE, begin, lx->pos);
            else
                emit_invalid(lx, ZY_LEX_ERR_BAD_RUNE, begin);
            return;
        }
        lx->pos++;
        /* A backslash cannot protect a line break. */
        if (c == '\\' && lx->pos < lx->length && !break_length(lx, 0))
            lx->pos++;
    }
    emit_invalid(lx, quote == '"' ? ZY_LEX_ERR_OPEN_TEXT
                                  : ZY_LEX_ERR_OPEN_RUNE, begin);
}

static void symbol(Lexer *lx) {
    size_t begin = lx->pos;
    for (size_t i = 0; i < sizeof symbols / sizeof *symbols; i++) {
        const Spelling *s = &symbols[i];
        size_t size = strlen(s->text);
        if (size > lx->length - begin ||
            memcmp(s->text, lx->bytes + begin, size) != 0)
            continue;
        lx->pos += size;
        emit(lx, s->kind, s->code, ZY_LEX_ERR_NONE, begin, lx->pos);
        if (s->code == ZY_D_LPAREN || s->code == ZY_D_LBRACKET ||
            s->code == ZY_D_LBRACE)
            lx->depth++;
        else if ((s->code == ZY_D_RPAREN || s->code == ZY_D_RBRACKET ||
                  s->code == ZY_D_RBRACE) && lx->depth > 0)
            lx->depth--;
        return;
    }
    if (look(lx, 0) >= 0x80)
        while (look(lx, 0) >= 0x80) lx->pos++;
    else
        lx->pos++;
    emit_invalid(lx, ZY_LEX_ERR_BAD_CHAR, begin);
}

static void next_lexeme(Lexer *lx) {
    int c = look(lx, 0);
    size_t size = break_length(lx, 0);

    if (size) {
        line_break(lx, size);
    } else if (c == ' ' || c == '\t') {
        lx->pos++;
    } else if (c == '>' && look(lx, 1) == '>') {
        if (look(lx, 2) == '>') {
            block_comment(lx);
        } else {
            while (lx->pos < lx->length && !break_length(lx, 0)) lx->pos++;
        }
    } else if (c == '<' && look(lx, 1) == '<' && look(lx, 2) == '<') {
        lx->pos += 3;
        emit_invalid(lx, ZY_LEX_ERR_STRAY_COMMENT_END, lx->pos - 3);
    } else if (is_name_start(c)) {
        name(lx);
    } else if (is_digit(c)) {
        number(lx);
    } else if (c == '"' || c == '\'') {
        quoted(lx);
    } else {
        symbol(lx);
    }
}

static void finish(Lexer *lx) {
    size_t end = lx->length;
    if (!lx->at_line_start) /* tokens since the last NEWLINE */
        push(lx, ZY_T_NEWLINE, ZY_C_NONE, ZY_LEX_ERR_NONE, end, end);
    for (size_t i = 0; i < lx->level_count; i++)
        push(lx, ZY_T_DEDENT, ZY_C_NONE, ZY_LEX_ERR_NONE, end, end);
    push(lx, ZY_T_EOF, ZY_C_NONE, ZY_LEX_ERR_NONE, end, end);
}

ZyLexStatus zy_tokens_open(ZySource source, ZyTokenStream **out) {
    if (!out) return ZY_LEX_BAD_ARGUMENT;
    *out = NULL;
    if (!source.bytes && source.length > 0) return ZY_LEX_BAD_ARGUMENT;

    ZyTokenStream *stream = malloc(sizeof *stream);
    if (!stream) return ZY_LEX_OOM;
    *stream = (ZyTokenStream){0};

    Lexer lx = {
        .bytes = source.bytes,
        .length = source.length,
        .file_id = source.file_id,
        .stream = stream,
        .at_line_start = true,
    };
    if (look(&lx, 0) == 0xEF && look(&lx, 1) == 0xBB && look(&lx, 2) == 0xBF)
        lx.pos = 3;
    measure_indent(&lx);
    while (!lx.oom && lx.pos < lx.length) next_lexeme(&lx);
    finish(&lx);
    free(lx.levels);

    if (lx.oom) {
        zy_tokens_close(stream);
        return ZY_LEX_OOM;
    }
    *out = stream;
    return ZY_LEX_READY;
}

ZyToken zy_tokens_peek(const ZyTokenStream *stream, size_t ahead) {
    size_t last = stream->count - 1; /* EOF */
    size_t left = last - stream->current;
    return stream->tokens[ahead < left ? stream->current + ahead : last];
}

ZyToken zy_tokens_advance(ZyTokenStream *stream) {
    ZyToken token = stream->tokens[stream->current];
    if (stream->current < stream->count - 1) stream->current++;
    return token;
}

void zy_tokens_close(ZyTokenStream *stream) {
    if (!stream) return;
    free(stream->tokens);
    free(stream);
}
