/*
 * Tests for the ZYRON C17 lexer. Every expectation is derived from the
 * contract comments in include/lexer/lexer.h.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "lexer/lexer.h"
#include "support/check.h"

#define FILE_ID 7u
#define COUNT(arr) (sizeof(arr) / sizeof((arr)[0]))
/* lit must be a string literal: its length is sizeof(lit) - 1. */
#define RUN(name, lit, arr) expect((name), (lit), sizeof(lit) - 1, (arr), COUNT(arr))

typedef struct {
    ZyTokenKind kind;
    ZyTokenCode code;
    ZyLexError error;
    size_t begin;
    size_t end;
} Exp;

#define TOK(k, c, err, b, n) { (k), (c), (err), (size_t)(b), (size_t)(n) }
#define TK_NAME(b, n)     TOK(ZY_T_NAME, ZY_C_NONE, ZY_LEX_ERR_NONE, b, n)
#define TK_WHOLE(b, n)    TOK(ZY_T_WHOLE, ZY_C_NONE, ZY_LEX_ERR_NONE, b, n)
#define TK_REAL(b, n)     TOK(ZY_T_REAL, ZY_C_NONE, ZY_LEX_ERR_NONE, b, n)
#define TK_TEXT(b, n)     TOK(ZY_T_TEXT, ZY_C_NONE, ZY_LEX_ERR_NONE, b, n)
#define TK_RUNE(b, n)     TOK(ZY_T_RUNE, ZY_C_NONE, ZY_LEX_ERR_NONE, b, n)
#define TK_KW(c, b, n)    TOK(ZY_T_KEYWORD, c, ZY_LEX_ERR_NONE, b, n)
#define TK_OP(c, b, n)    TOK(ZY_T_OPERATOR, c, ZY_LEX_ERR_NONE, b, n)
#define TK_DL(c, b, n)    TOK(ZY_T_DELIMITER, c, ZY_LEX_ERR_NONE, b, n)
#define TK_NL(b, n)       TOK(ZY_T_NEWLINE, ZY_C_NONE, ZY_LEX_ERR_NONE, b, n)
#define TK_IND(b, n)      TOK(ZY_T_INDENT, ZY_C_NONE, ZY_LEX_ERR_NONE, b, n)
#define TK_DED(b, n)      TOK(ZY_T_DEDENT, ZY_C_NONE, ZY_LEX_ERR_NONE, b, n)
#define TK_EOF(b)         TOK(ZY_T_EOF, ZY_C_NONE, ZY_LEX_ERR_NONE, b, b)
#define TK_BAD(err, b, n) TOK(ZY_T_INVALID, ZY_C_NONE, err, b, n)

static char sentinel_byte; /* marks *out so a failed open must overwrite it with NULL */

static void die(const char *name, const char *message) {
    fprintf(stderr, "%s: %s\n", name, message);
    exit(EXIT_FAILURE);
}

static int same(ZyToken got, Exp want) {
    return got.kind == want.kind && got.code == want.code && got.error == want.error &&
           got.span.file_id == FILE_ID && got.span.begin == want.begin &&
           got.span.end == want.end;
}

static void report(const char *name, size_t index, const char *where, Exp want, ZyToken got) {
    fprintf(stderr,
            "%s: token %zu (%s) mismatch\n"
            "  expected kind=%d code=%d error=%d span=[%zu,%zu) file_id=%d\n"
            "  actual   kind=%d code=%d error=%d span=[%zu,%zu) file_id=%lu\n",
            name, index, where,
            (int)want.kind, (int)want.code, (int)want.error, want.begin, want.end, (int)FILE_ID,
            (int)got.kind, (int)got.code, (int)got.error, got.span.begin, got.span.end,
            (unsigned long)got.span.file_id);
    exit(EXIT_FAILURE);
}

/* Opens a stream over a copy of the source (exact-size heap buffer, so ASan
 * sees any overread), compares every token, checks EOF stability and closes. */
static void expect(const char *name, const char *source, size_t length,
                   const Exp *want, size_t count) {
    char *bytes = NULL;
    ZyTokenStream *stream = NULL;
    ZySource src;
    size_t i, ahead, idx;

    if (count == 0 || want[count - 1].kind != ZY_T_EOF) die(name, "test table must end with EOF");
    if (length > 0) {
        bytes = malloc(length);
        if (bytes == NULL) die(name, "malloc failed");
        memcpy(bytes, source, length);
    }
    src.bytes = bytes;
    src.length = length;
    src.file_id = FILE_ID;
    if (zy_tokens_open(src, &stream) != ZY_LEX_READY || stream == NULL)
        die(name, "open did not return ZY_LEX_READY");

    for (i = 0; i < count; i++) {
        for (ahead = 0; ahead < 3; ahead++) {
            ZyToken peeked;
            idx = (i + ahead < count) ? i + ahead : count - 1;
            peeked = zy_tokens_peek(stream, ahead);
            if (!same(peeked, want[idx])) report(name, i, "peek", want[idx], peeked);
        }
        {
            ZyToken taken = zy_tokens_advance(stream);
            if (!same(taken, want[i])) report(name, i, "advance", want[i], taken);
        }
    }

    /* EOF is stable: peek and advance keep returning it. */
    for (ahead = 0; ahead < 3; ahead++) {
        ZyToken past = zy_tokens_peek(stream, ahead);
        if (!same(past, want[count - 1])) report(name, count, "peek past end", want[count - 1], past);
    }
    if (!same(zy_tokens_peek(stream, 1000), want[count - 1]))
        report(name, count, "peek far past end", want[count - 1], zy_tokens_peek(stream, 1000));
    for (i = 0; i < 2; i++) {
        ZyToken after = zy_tokens_advance(stream);
        if (!same(after, want[count - 1])) report(name, count, "advance past end", want[count - 1], after);
    }

    zy_tokens_close(stream);
    free(bytes);
}

/* One lexeme followed by no line break: X(0,n), NEWLINE(n,n), EOF(n). */
static void expect_single(const char *text, ZyTokenKind kind, ZyTokenCode code, ZyLexError error) {
    size_t n = strlen(text);
    Exp want[3];
    want[0] = (Exp){kind, code, error, 0, n};
    want[1] = (Exp){ZY_T_NEWLINE, ZY_C_NONE, ZY_LEX_ERR_NONE, n, n};
    want[2] = (Exp){ZY_T_EOF, ZY_C_NONE, ZY_LEX_ERR_NONE, n, n};
    expect(text, text, n, want, COUNT(want));
}

/* ---------- 1-3: sample programs, blocks, dedent ---------- */

static void test_samples(void) {
    const Exp first[] = {
        TK_NAME(0, 1), TK_OP(ZY_OP_ASSIGN, 2, 3), TK_WHOLE(4, 5), TK_OP(ZY_OP_PLUS, 6, 7),
        TK_WHOLE(8, 9), TK_NL(9, 10), TK_NAME(10, 14), TK_DL(ZY_D_LPAREN, 14, 15),
        TK_NAME(15, 16), TK_DL(ZY_D_RPAREN, 16, 17), TK_NL(17, 17), TK_EOF(17),
    };
    RUN("x = 2 + 3 / show(x), no final line break", "x = 2 + 3\nshow(x)", first);

    /* Brackets and braces span lines: no NEWLINE/INDENT inside them. */
    const Exp map[] = {
        TK_NAME(0, 7), TK_OP(ZY_OP_ASSIGN, 8, 9), TK_DL(ZY_D_LBRACKET, 10, 11),
        TK_WHOLE(11, 13), TK_DL(ZY_D_COMMA, 13, 14), TK_WHOLE(15, 17), TK_DL(ZY_D_COMMA, 17, 18),
        TK_WHOLE(19, 21), TK_DL(ZY_D_RBRACKET, 21, 22), TK_NL(22, 23),
        TK_NAME(23, 30), TK_OP(ZY_OP_ASSIGN, 31, 32), TK_DL(ZY_D_LBRACE, 33, 34),
        TK_TEXT(39, 45), TK_DL(ZY_D_COLON, 45, 46), TK_TEXT(47, 55), TK_DL(ZY_D_COMMA, 55, 56),
        TK_TEXT(61, 66), TK_DL(ZY_D_COLON, 66, 67), TK_WHOLE(68, 70),
        TK_DL(ZY_D_RBRACE, 71, 72), TK_NL(72, 73),
        TK_NAME(73, 77), TK_DL(ZY_D_LPAREN, 77, 78), TK_NAME(78, 85), TK_DL(ZY_D_LBRACKET, 85, 86),
        TK_WHOLE(86, 87), TK_DL(ZY_D_RBRACKET, 87, 88), TK_DL(ZY_D_RPAREN, 88, 89), TK_NL(89, 90),
        TK_NAME(90, 94), TK_DL(ZY_D_LPAREN, 94, 95), TK_NAME(95, 102), TK_DL(ZY_D_LBRACKET, 102, 103),
        TK_TEXT(103, 109), TK_DL(ZY_D_RBRACKET, 109, 110), TK_DL(ZY_D_RPAREN, 110, 111),
        TK_NL(111, 112), TK_EOF(112),
    };
    RUN("multi-line map and numbers", "numbers = [10, 20, 30]\n"
        "student = {\n"
        "    \"name\": \"Zaynab\",\n"
        "    \"age\": 18\n"
        "}\n"
        "show(numbers[0])\n"
        "show(student[\"name\"])\n", map);

    /* Two nested blocks closed by two DEDENTs at end of input. */
    const Exp nested[] = {
        TK_KW(ZY_KW_FUNC, 0, 4), TK_NAME(5, 6), TK_NL(6, 7),
        TK_IND(7, 11), TK_KW(ZY_KW_CYCLE, 11, 16), TK_NAME(17, 18), TK_NL(18, 19),
        TK_IND(19, 27), TK_NAME(27, 31), TK_DL(ZY_D_LPAREN, 31, 32), TK_NAME(32, 33),
        TK_DL(ZY_D_RPAREN, 33, 34), TK_NL(34, 35), TK_DED(35, 35), TK_DED(35, 35), TK_EOF(35),
    };
    RUN("two nested blocks closed at EOF", "func f\n    cycle x\n        show(x)\n", nested);

    /* Same blocks, dedent to column 0 in the middle of the file. */
    const Exp middle[] = {
        TK_KW(ZY_KW_FUNC, 0, 4), TK_NAME(5, 6), TK_NL(6, 7),
        TK_IND(7, 11), TK_KW(ZY_KW_CYCLE, 11, 16), TK_NAME(17, 18), TK_NL(18, 19),
        TK_IND(19, 27), TK_NAME(27, 31), TK_DL(ZY_D_LPAREN, 31, 32), TK_NAME(32, 33),
        TK_DL(ZY_D_RPAREN, 33, 34), TK_NL(34, 35), TK_DED(35, 35), TK_DED(35, 35),
        TK_NAME(35, 36), TK_NL(36, 37), TK_EOF(37),
    };
    RUN("two dedents in the middle of a file", "func f\n    cycle x\n        show(x)\ny\n", middle);

    /* One level: the dedent comes before the first token of the line. */
    const Exp one[] = {
        TK_NAME(0, 1), TK_NL(1, 2), TK_IND(2, 6), TK_NAME(6, 7), TK_NL(7, 8),
        TK_DED(8, 8), TK_NAME(8, 9), TK_NL(9, 10), TK_EOF(10),
    };
    RUN("one dedent mid-file", "a\n    b\nc\n", one);
}

/* ---------- 4: empty input, blank lines, comment-only input ---------- */

static void test_empty_and_blank(void) {
    const Exp only_eof[] = { TK_EOF(0) };
    expect("empty input (NULL, 0)", NULL, 0, only_eof, COUNT(only_eof));

    const Exp blank[] = { TK_EOF(8) };
    RUN("blank lines with spaces and tabs", "\n\n   \n\t\n", blank);

    const Exp comments[] = { TK_EOF(20) };
    RUN("comment-only input", ">> note\n>>> a\nb\n<<<\n", comments);
}

/* ---------- 5: comments and shl/shr ---------- */

static void test_comments(void) {
    const Exp one_line[] = { TK_NAME(12, 13), TK_NL(13, 14), TK_EOF(14) };
    RUN("block comment on one line before code", ">>> one <<< x\n", one_line);

    const Exp after_code[] = {
        TK_NAME(0, 1), TK_OP(ZY_OP_ASSIGN, 2, 3), TK_WHOLE(4, 5), TK_NL(13, 14), TK_EOF(14),
    };
    RUN("line comment after code", "x = 1 >> note\n", after_code);

    const Exp across[] = {
        TK_NAME(0, 1), TK_NAME(14, 15), TK_NL(15, 16), TK_EOF(16),
    };
    RUN("block comment across lines, code after", "x >>> a\nb\n<<< y\n", across);

    const Exp inside_block[] = {
        TK_NAME(0, 1), TK_NL(1, 2), TK_IND(2, 6), TK_NAME(6, 7), TK_NL(7, 8),
        TK_NAME(24, 25), TK_NL(25, 26), TK_DED(26, 26), TK_EOF(26),
    };
    RUN("comment-only line inside a block", "a\n    b\n    >> note\n    c\n", inside_block);

    const Exp marker_in_text[] = {
        TK_NAME(0, 1), TK_OP(ZY_OP_ASSIGN, 2, 3), TK_TEXT(4, 13), TK_NL(13, 14), TK_EOF(14),
    };
    RUN("comment markers inside text", "s = \"a >>> b\"\n", marker_in_text);

    const Exp shifts[] = {
        TK_NAME(0, 1), TK_KW(ZY_KW_SHL, 2, 5), TK_NAME(6, 7), TK_KW(ZY_KW_SHR, 8, 11),
        TK_NAME(12, 13), TK_NL(13, 14), TK_EOF(14),
    };
    RUN("shl and shr keywords", "a shl b shr c\n", shifts);

    const Exp inline_block[] = {
        TK_NAME(0, 1), TK_NAME(12, 13), TK_NL(13, 14), TK_EOF(14),
    };
    RUN("block comment in the middle of a line", "x >>> c <<< y\n", inline_block);

    /* Block comments do not nest: the first <<< closes the comment. */
    const Exp not_nested[] = {
        TK_NAME(16, 17), TK_BAD(ZY_LEX_ERR_STRAY_COMMENT_END, 18, 21), TK_NL(21, 22), TK_EOF(22),
    };
    RUN("block comments do not nest", ">>> a >>> b <<< c <<<\n", not_nested);

    /* A << inside a line comment is not a block-comment end. */
    const Exp line_comment_marker[] = { TK_EOF(11) };
    RUN("<<< inside a >> comment", ">> a <<< b\n", line_comment_marker);
}

/* ---------- 6: keywords and look-alike names ---------- */

static void test_keywords_and_names(void) {
    static const struct { const char *text; ZyTokenCode code; } keywords[] = {
        {"when", ZY_KW_WHEN}, {"maybe", ZY_KW_MAYBE}, {"else", ZY_KW_ELSE},
        {"cycle", ZY_KW_CYCLE}, {"until", ZY_KW_UNTIL}, {"within", ZY_KW_WITHIN},
        {"stop", ZY_KW_STOP}, {"skip", ZY_KW_SKIP}, {"null", ZY_KW_NULL},
        {"func", ZY_KW_FUNC}, {"give", ZY_KW_GIVE}, {"emit", ZY_KW_EMIT},
        {"true", ZY_KW_TRUE}, {"false", ZY_KW_FALSE}, {"nil", ZY_KW_NIL},
        {"and", ZY_KW_AND}, {"or", ZY_KW_OR}, {"not", ZY_KW_NOT},
        {"use", ZY_KW_USE}, {"blueprint", ZY_KW_BLUEPRINT}, {"this", ZY_KW_THIS},
        {"attempt", ZY_KW_ATTEMPT}, {"rescue", ZY_KW_RESCUE}, {"ensure", ZY_KW_ENSURE},
        {"trigger", ZY_KW_TRIGGER}, {"seal", ZY_KW_SEAL}, {"async", ZY_KW_ASYNC},
        {"await", ZY_KW_AWAIT}, {"shl", ZY_KW_SHL}, {"shr", ZY_KW_SHR},
    };
    size_t i;
    for (i = 0; i < COUNT(keywords); i++)
        expect_single(keywords[i].text, ZY_T_KEYWORD, keywords[i].code, ZY_LEX_ERR_NONE);

    static const char *const names[] = {
        "whenever", "Stop", "_x1", "When", "nil_", "_", "x1_y", "shlx", "elsewhere", "NULL",
    };
    for (i = 0; i < COUNT(names); i++)
        expect_single(names[i], ZY_T_NAME, ZY_C_NONE, ZY_LEX_ERR_NONE);
}

/* ---------- 7: operators and delimiters ---------- */

static void test_operators_and_delimiters(void) {
    static const struct { const char *text; ZyTokenCode code; } operators[] = {
        {"+", ZY_OP_PLUS}, {"-", ZY_OP_MINUS}, {"*", ZY_OP_STAR}, {"/", ZY_OP_SLASH},
        {"//", ZY_OP_FLOOR}, {"%", ZY_OP_PERCENT}, {"**", ZY_OP_POWER},
        {"==", ZY_OP_EQ}, {"!=", ZY_OP_NE}, {">", ZY_OP_GT}, {"<", ZY_OP_LT},
        {">=", ZY_OP_GE}, {"<=", ZY_OP_LE}, {"=", ZY_OP_ASSIGN},
        {"+=", ZY_OP_PLUS_ASSIGN}, {"-=", ZY_OP_MINUS_ASSIGN}, {"*=", ZY_OP_STAR_ASSIGN},
        {"/=", ZY_OP_SLASH_ASSIGN}, {"//=", ZY_OP_FLOOR_ASSIGN},
        {"%=", ZY_OP_PERCENT_ASSIGN}, {"**=", ZY_OP_POWER_ASSIGN},
        {"&", ZY_OP_BIT_AND}, {"|", ZY_OP_BIT_OR}, {"^", ZY_OP_BIT_XOR}, {"~", ZY_OP_BIT_NOT},
        {"?\?", ZY_OP_NIL_OR}, {"?\?=", ZY_OP_NIL_ASSIGN}, {"?.", ZY_OP_NIL_DOT},
        {".", ZY_OP_DOT}, {"->", ZY_OP_ARROW},
    };
    static const struct { const char *text; ZyTokenCode code; } delimiters[] = {
        {"(", ZY_D_LPAREN}, {")", ZY_D_RPAREN}, {"[", ZY_D_LBRACKET}, {"]", ZY_D_RBRACKET},
        {"{", ZY_D_LBRACE}, {"}", ZY_D_RBRACE}, {",", ZY_D_COMMA}, {":", ZY_D_COLON},
    };
    size_t i;
    for (i = 0; i < COUNT(operators); i++)
        expect_single(operators[i].text, ZY_T_OPERATOR, operators[i].code, ZY_LEX_ERR_NONE);
    for (i = 0; i < COUNT(delimiters); i++)
        expect_single(delimiters[i].text, ZY_T_DELIMITER, delimiters[i].code, ZY_LEX_ERR_NONE);

    /* Single ! ? $ @ are unknown bytes. */
    expect_single("!", ZY_T_INVALID, ZY_C_NONE, ZY_LEX_ERR_BAD_CHAR);
    expect_single("?", ZY_T_INVALID, ZY_C_NONE, ZY_LEX_ERR_BAD_CHAR);
    expect_single("$", ZY_T_INVALID, ZY_C_NONE, ZY_LEX_ERR_BAD_CHAR);
    expect_single("@", ZY_T_INVALID, ZY_C_NONE, ZY_LEX_ERR_BAD_CHAR);

    /* Longest match inside a line. */
    const Exp power_assign[] = {
        TK_NAME(0, 1), TK_OP(ZY_OP_POWER_ASSIGN, 1, 4), TK_NAME(4, 5), TK_NL(5, 6), TK_EOF(6),
    };
    RUN("a**=b", "a**=b\n", power_assign);

    const Exp eq_then_assign[] = {
        TK_NAME(0, 1), TK_OP(ZY_OP_EQ, 1, 3), TK_OP(ZY_OP_ASSIGN, 3, 4), TK_NAME(4, 5),
        TK_NL(5, 6), TK_EOF(6),
    };
    RUN("a===b is == then =", "a===b\n", eq_then_assign);

    const Exp nil_ops[] = {
        TK_NAME(0, 1), TK_OP(ZY_OP_NIL_ASSIGN, 1, 4), TK_NAME(4, 5), TK_OP(ZY_OP_NIL_DOT, 6, 8),
        TK_NAME(8, 9), TK_NL(9, 10), TK_EOF(10),
    };
    RUN("x?\?=y ?.z", "x?\?=y ?.z\n", nil_ops);

    const Exp two_lts[] = {
        TK_NAME(0, 1), TK_OP(ZY_OP_LT, 1, 2), TK_OP(ZY_OP_LT, 2, 3), TK_NAME(3, 4),
        TK_NL(4, 5), TK_EOF(5),
    };
    RUN("a<<b is two <", "a<<b\n", two_lts);

    const Exp dotted[] = {
        TK_NAME(0, 1), TK_OP(ZY_OP_DOT, 1, 2), TK_NAME(2, 3), TK_NL(3, 4), TK_EOF(4),
    };
    RUN("a.b", "a.b\n", dotted);

    const Exp arrow[] = {
        TK_NAME(0, 1), TK_DL(ZY_D_LPAREN, 1, 2), TK_DL(ZY_D_RPAREN, 2, 3),
        TK_OP(ZY_OP_ARROW, 3, 5), TK_NAME(5, 6), TK_NL(6, 7), TK_EOF(7),
    };
    RUN("f()->x", "f()->x\n", arrow);
}

/* ---------- 8: numbers ---------- */

static void test_numbers(void) {
    expect_single("42", ZY_T_WHOLE, ZY_C_NONE, ZY_LEX_ERR_NONE);
    expect_single("3.14", ZY_T_REAL, ZY_C_NONE, ZY_LEX_ERR_NONE);
    expect_single("1.5", ZY_T_REAL, ZY_C_NONE, ZY_LEX_ERR_NONE);
    expect_single("1e5", ZY_T_REAL, ZY_C_NONE, ZY_LEX_ERR_NONE);
    expect_single("1e+5", ZY_T_REAL, ZY_C_NONE, ZY_LEX_ERR_NONE);
    expect_single("2.5e-3", ZY_T_REAL, ZY_C_NONE, ZY_LEX_ERR_NONE);

    /* "1." is WHOLE then DOT, not a REAL. */
    const Exp trailing_dot[] = {
        TK_WHOLE(0, 1), TK_OP(ZY_OP_DOT, 1, 2), TK_NL(2, 2), TK_EOF(2),
    };
    RUN("1. is WHOLE then DOT", "1.", trailing_dot);

    const Exp dot_name[] = {
        TK_WHOLE(0, 1), TK_OP(ZY_OP_DOT, 1, 2), TK_NAME(2, 6), TK_NL(6, 6), TK_EOF(6),
    };
    RUN("1.name is WHOLE, DOT, NAME", "1.name", dot_name);

    expect_single("12abc", ZY_T_INVALID, ZY_C_NONE, ZY_LEX_ERR_BAD_NUMBER);
    expect_single("1e", ZY_T_INVALID, ZY_C_NONE, ZY_LEX_ERR_BAD_NUMBER);
    expect_single("1_000", ZY_T_INVALID, ZY_C_NONE, ZY_LEX_ERR_BAD_NUMBER);
    expect_single("1E5", ZY_T_INVALID, ZY_C_NONE, ZY_LEX_ERR_BAD_NUMBER);
}

/* ---------- 9: text and rune ---------- */

static void test_text_and_runes(void) {
    expect_single("\"a\\\"b\"", ZY_T_TEXT, ZY_C_NONE, ZY_LEX_ERR_NONE);        /* "a\"b" */
    expect_single("\"it\\'s\"", ZY_T_TEXT, ZY_C_NONE, ZY_LEX_ERR_NONE);        /* "it\'s" */
    expect_single("\"\"", ZY_T_TEXT, ZY_C_NONE, ZY_LEX_ERR_NONE);              /* empty */
    /* "привет" in UTF-8, 12 bytes plus quotes. */
    expect_single("\"\xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82\"",
                  ZY_T_TEXT, ZY_C_NONE, ZY_LEX_ERR_NONE);

    expect_single("'Z'", ZY_T_RUNE, ZY_C_NONE, ZY_LEX_ERR_NONE);
    expect_single("'\xD0\xB6'", ZY_T_RUNE, ZY_C_NONE, ZY_LEX_ERR_NONE);       /* Cyrillic zhe */
    expect_single("'\\n'", ZY_T_RUNE, ZY_C_NONE, ZY_LEX_ERR_NONE);            /* '\n' escape */
    expect_single("'\\''", ZY_T_RUNE, ZY_C_NONE, ZY_LEX_ERR_NONE);            /* escaped quote */

    expect_single("''", ZY_T_INVALID, ZY_C_NONE, ZY_LEX_ERR_BAD_RUNE);
    expect_single("'ab'", ZY_T_INVALID, ZY_C_NONE, ZY_LEX_ERR_BAD_RUNE);
    expect_single("'\xD0\xB6\xD0\xB6'", ZY_T_INVALID, ZY_C_NONE, ZY_LEX_ERR_BAD_RUNE);
    /* Backslash then a non-ASCII character is not one ASCII character. */
    expect_single("'\\\xD0\xB6'", ZY_T_INVALID, ZY_C_NONE, ZY_LEX_ERR_BAD_RUNE);
    expect_single("'\\\xFF'", ZY_T_INVALID, ZY_C_NONE, ZY_LEX_ERR_BAD_RUNE);
    /* UTF-8 encoding of a surrogate (U+D800) is not a valid character. */
    expect_single("'\xED\xA0\x80'", ZY_T_INVALID, ZY_C_NONE, ZY_LEX_ERR_BAD_RUNE);

    /* A lone CR is ordinary content inside TEXT. */
    expect_single("\"a\rb\"", ZY_T_TEXT, ZY_C_NONE, ZY_LEX_ERR_NONE);

    /* Unclosed at end of file. */
    expect_single("\"abc", ZY_T_INVALID, ZY_C_NONE, ZY_LEX_ERR_OPEN_TEXT);
    expect_single("'a", ZY_T_INVALID, ZY_C_NONE, ZY_LEX_ERR_OPEN_RUNE);

    /* Unclosed at end of line: span stops before the line break. */
    const Exp open_text_line[] = {
        TK_BAD(ZY_LEX_ERR_OPEN_TEXT, 0, 4), TK_NL(4, 5), TK_EOF(5),
    };
    RUN("open text at end of line", "\"abc\n", open_text_line);

    const Exp open_rune_line[] = {
        TK_BAD(ZY_LEX_ERR_OPEN_RUNE, 0, 2), TK_NL(2, 3), TK_EOF(3),
    };
    RUN("open rune at end of line", "'a\n", open_rune_line);
}

/* ---------- 10: every error, followed by a correct line ---------- */

static void test_errors(void) {
    const Exp bad_char[] = {
        TK_NAME(0, 1), TK_BAD(ZY_LEX_ERR_BAD_CHAR, 2, 3), TK_NAME(4, 5), TK_NL(5, 6),
        TK_NAME(6, 7), TK_NL(7, 8), TK_EOF(8),
    };
    RUN("BAD_CHAR ! then next line", "a ! b\nc\n", bad_char);

    /* A run of non-ASCII bytes is one INVALID token. */
    const Exp bad_char_run[] = {
        TK_NAME(0, 1), TK_BAD(ZY_LEX_ERR_BAD_CHAR, 2, 6), TK_NAME(7, 8), TK_NL(8, 9), TK_EOF(9),
    };
    RUN("BAD_CHAR non-ASCII run", "x \xC3\xA9\xC3\xA9 y\n", bad_char_run);

    const Exp bad_number[] = {
        TK_BAD(ZY_LEX_ERR_BAD_NUMBER, 0, 5), TK_NL(5, 6), TK_NAME(6, 7), TK_NL(7, 8), TK_EOF(8),
    };
    RUN("BAD_NUMBER 12abc then next line", "12abc\nz\n", bad_number);

    const Exp open_text[] = {
        TK_BAD(ZY_LEX_ERR_OPEN_TEXT, 0, 4), TK_NL(4, 5), TK_NAME(5, 6), TK_NL(6, 7), TK_EOF(7),
    };
    RUN("OPEN_TEXT then next line", "\"abc\nz\n", open_text);

    const Exp bad_rune[] = {
        TK_BAD(ZY_LEX_ERR_BAD_RUNE, 0, 2), TK_NL(2, 3), TK_NAME(3, 4), TK_NL(4, 5), TK_EOF(5),
    };
    RUN("BAD_RUNE empty then next line", "''\nz\n", bad_rune);

    const Exp open_rune[] = {
        TK_BAD(ZY_LEX_ERR_OPEN_RUNE, 0, 2), TK_NL(2, 3), TK_NAME(3, 4), TK_NL(4, 5), TK_EOF(5),
    };
    RUN("OPEN_RUNE then next line", "'a\nz\n", open_rune);

    /* Backslash before a line break: the span stops before the break. */
    const Exp open_text_backslash_lf[] = {
        TK_BAD(ZY_LEX_ERR_OPEN_TEXT, 0, 3), TK_NL(3, 4), TK_EOF(4),
    };
    RUN("OPEN_TEXT backslash then LF", "\"a\\\n", open_text_backslash_lf);

    const Exp open_text_backslash_crlf[] = {
        TK_BAD(ZY_LEX_ERR_OPEN_TEXT, 0, 3), TK_NL(3, 5), TK_EOF(5),
    };
    RUN("OPEN_TEXT backslash then CRLF", "\"a\\\r\n", open_text_backslash_crlf);

    const Exp open_rune_crlf[] = {
        TK_BAD(ZY_LEX_ERR_OPEN_RUNE, 0, 2), TK_NL(2, 4), TK_EOF(4),
    };
    RUN("OPEN_RUNE before CRLF", "'a\r\n", open_rune_crlf);

    /* The comment swallows the rest of the file, so there is no following line. */
    const Exp open_comment[] = {
        TK_NAME(0, 1), TK_BAD(ZY_LEX_ERR_OPEN_COMMENT, 2, 10), TK_NL(10, 10), TK_EOF(10),
    };
    RUN("OPEN_COMMENT runs to end of file", "x >>> open", open_comment);

    const Exp stray_end[] = {
        TK_NAME(0, 1), TK_BAD(ZY_LEX_ERR_STRAY_COMMENT_END, 2, 5), TK_NAME(6, 7), TK_NL(7, 8),
        TK_NAME(8, 9), TK_NL(9, 10), TK_EOF(10),
    };
    RUN("STRAY_COMMENT_END then next line", "a <<< b\nc\n", stray_end);

    const Exp tab_indent[] = {
        TK_NAME(0, 1), TK_NL(1, 2), TK_BAD(ZY_LEX_ERR_TAB_INDENT, 2, 3), TK_NAME(3, 4),
        TK_NL(4, 5), TK_NAME(5, 6), TK_NL(6, 7), TK_EOF(7),
    };
    RUN("TAB_INDENT then next line", "a\n\tb\nc\n", tab_indent);

    const Exp tab_after_spaces[] = {
        TK_NAME(0, 1), TK_NL(1, 2), TK_BAD(ZY_LEX_ERR_TAB_INDENT, 2, 4), TK_NAME(4, 5),
        TK_NL(5, 6), TK_NAME(6, 7), TK_NL(7, 8), TK_EOF(8),
    };
    RUN("TAB_INDENT after spaces", "a\n \tb\nc\n", tab_after_spaces);

    const Exp tab_first_line[] = {
        TK_BAD(ZY_LEX_ERR_TAB_INDENT, 0, 1), TK_NAME(1, 2), TK_NL(2, 3), TK_EOF(3),
    };
    RUN("TAB_INDENT on the first line", "\tx\n", tab_first_line);

    const Exp bad_indent_two[] = {
        TK_NAME(0, 1), TK_NL(1, 2), TK_BAD(ZY_LEX_ERR_BAD_INDENT, 2, 4), TK_IND(2, 4),
        TK_NAME(4, 5), TK_NL(5, 6), TK_DED(6, 6), TK_NAME(6, 7), TK_NL(7, 8), TK_EOF(8),
    };
    RUN("BAD_INDENT for +2 then INDENT", "a\n  b\nc\n", bad_indent_two);

    /* Dedent to column 2 when the open levels are 0 and 4: unknown level. */
    const Exp bad_indent_dedent[] = {
        TK_NAME(0, 1), TK_NL(1, 2), TK_IND(2, 6), TK_NAME(6, 7), TK_NL(7, 8),
        TK_DED(10, 10), TK_BAD(ZY_LEX_ERR_BAD_INDENT, 8, 10), TK_NAME(10, 11), TK_NL(11, 12),
        TK_EOF(12),
    };
    RUN("BAD_INDENT dedent to unknown level", "a\n    b\n  c\n", bad_indent_dedent);

    /* Stray closers at depth 0 are plain DELIMITERs. */
    const Exp stray_closer[] = {
        TK_NAME(0, 1), TK_DL(ZY_D_RBRACKET, 2, 3), TK_NL(3, 4), TK_NAME(4, 5), TK_NL(5, 6),
        TK_EOF(6),
    };
    RUN("stray ] then next line", "a ]\nb\n", stray_closer);

    /* Any closer lowers the depth, even a mismatched one. */
    const Exp mismatched[] = {
        TK_DL(ZY_D_LPAREN, 0, 1), TK_DL(ZY_D_RBRACKET, 1, 2), TK_NL(2, 3), TK_NAME(3, 4),
        TK_NL(4, 5), TK_EOF(5),
    };
    RUN("(] closes depth, newline emitted", "(]\nz\n", mismatched);
}

/* ---------- 11: indentation ---------- */

static void test_indentation(void) {
    const Exp four[] = {
        TK_NAME(0, 1), TK_NL(1, 2), TK_IND(2, 6), TK_NAME(6, 7), TK_NL(7, 8),
        TK_DED(8, 8), TK_EOF(8),
    };
    RUN("+4 INDENT spans the leading spaces", "a\n    b\n", four);

    const Exp nested_four[] = {
        TK_NAME(0, 1), TK_NL(1, 2), TK_IND(2, 6), TK_NAME(6, 7), TK_NL(7, 8),
        TK_IND(8, 16), TK_NAME(16, 17), TK_NL(17, 18), TK_DED(18, 18), TK_DED(18, 18),
        TK_EOF(18),
    };
    RUN("two +4 INDENTs", "a\n    b\n        c\n", nested_four);

    /* Leading spaces are counted before a >>> comment; the comment is skipped. */
    const Exp comment_first[] = {
        TK_NAME(0, 1), TK_NL(1, 2), TK_IND(2, 6), TK_NAME(16, 17), TK_NL(17, 18),
        TK_DED(18, 18), TK_EOF(18),
    };
    RUN("indent counted before a >>> comment", "a\n    >>> c <<< x\n", comment_first);

    /* Tab in the indentation of a line inside a block: level unchanged, no DEDENT. */
    const Exp tab_in_block[] = {
        TK_NAME(0, 1), TK_NL(1, 2), TK_IND(2, 6), TK_NAME(6, 7), TK_NL(7, 8),
        TK_BAD(ZY_LEX_ERR_TAB_INDENT, 8, 9), TK_NAME(9, 10), TK_NL(10, 11),
        TK_NAME(15, 16), TK_NL(16, 17), TK_DED(17, 17), TK_EOF(17),
    };
    RUN("TAB_INDENT inside a block keeps the level", "a\n    b\n\tc\n    d\n", tab_in_block);

    /* Open bracket and line break at end of file, inside an indented block. */
    const Exp bracket_in_block[] = {
        TK_NAME(0, 1), TK_NL(1, 2), TK_IND(2, 6), TK_DL(ZY_D_LPAREN, 6, 7), TK_WHOLE(7, 8),
        TK_NL(9, 9), TK_DED(9, 9), TK_EOF(9),
    };
    RUN("open bracket and LF at EOF inside a block", "a\n    (1\n", bracket_in_block);

    const Exp bracket_eof[] = {
        TK_DL(ZY_D_LPAREN, 0, 1), TK_WHOLE(1, 2), TK_NL(3, 3), TK_EOF(3),
    };
    RUN("open bracket and LF at EOF", "(1\n", bracket_eof);
}

/* ---------- 12: line breaks and bytes ---------- */

static void test_line_breaks_and_bytes(void) {
    const Exp crlf[] = {
        TK_NAME(0, 1), TK_NL(1, 3), TK_NAME(3, 4), TK_NL(4, 6), TK_EOF(6),
    };
    RUN("CRLF newlines span two bytes", "x\r\ny\r\n", crlf);

    const Exp lone_cr[] = {
        TK_NAME(0, 1), TK_BAD(ZY_LEX_ERR_BAD_CHAR, 1, 2), TK_NAME(2, 3), TK_NL(3, 4), TK_EOF(4),
    };
    RUN("lone CR is BAD_CHAR and not a line break", "x\ry\n", lone_cr);

    /* UTF-8 BOM at offset 0 is skipped and is not indentation. */
    const Exp bom[] = {
        TK_NAME(3, 4), TK_NL(4, 5), TK_EOF(5),
    };
    RUN("UTF-8 BOM skipped", "\xEF\xBB\xBFx\n", bom);

    const Exp nul[] = {
        TK_NAME(0, 1), TK_BAD(ZY_LEX_ERR_BAD_CHAR, 1, 2), TK_NAME(2, 3), TK_NL(3, 4), TK_EOF(4),
    };
    RUN("embedded NUL byte", "a\0b\n", nul);

    /* BOM, then indentation: the INDENT starts after the BOM, not at 0. */
    const Exp bom_indent[] = {
        TK_IND(3, 7), TK_NAME(7, 8), TK_NL(8, 9), TK_DED(9, 9), TK_EOF(9),
    };
    RUN("UTF-8 BOM then indentation", "\xEF\xBB\xBF    x\n", bom_indent);

    /* Line breaks inside a >>> comment do not end the line. */
    const Exp comment_break[] = {
        TK_NAME(0, 1), TK_NAME(14, 15), TK_NL(15, 16), TK_EOF(16),
    };
    RUN("LF inside >>> comment does not end the line", "x >>> a\nb <<< y\n", comment_break);
}

/* ---------- 13: bad arguments, closers and open brackets ---------- */

static void test_bad_arguments(void) {
    /* Documented precondition: bytes may be NULL only when length is 0. */
    ZySource bad = {NULL, 3, FILE_ID};
    ZyTokenStream *stream = (ZyTokenStream *)(void *)&sentinel_byte;
    if (zy_tokens_open(bad, &stream) != ZY_LEX_BAD_ARGUMENT) die("bad arguments", "NULL bytes with length 3");
    if (stream != NULL) die("bad arguments", "*out must be NULL after BAD_ARGUMENT");

    /* out == NULL is also a bad argument. */
    {
        ZySource ok = {"x\n", 2, FILE_ID};
        if (zy_tokens_open(ok, NULL) != ZY_LEX_BAD_ARGUMENT) die("bad arguments", "out == NULL");
    }

    zy_tokens_close(NULL);

    /* Open brackets at end of file: no error, and the NEWLINE is still emitted. */
    const Exp open_brackets[] = {
        TK_NAME(0, 1), TK_DL(ZY_D_LPAREN, 1, 2), TK_WHOLE(7, 8), TK_NL(8, 8), TK_EOF(8),
    };
    RUN("open bracket at end of file, no INDENT inside", "f(\n    1", open_brackets);
}

/* ---------- 15: large input ---------- */

static void test_large_input(void) {
    static const size_t lines = 200000;
    static const char line[] = "x = 1\n";
    const size_t per_line = sizeof(line) - 1;
    const size_t length = lines * per_line;
    char *bytes = malloc(length);
    ZySource src;
    ZyTokenStream *stream = NULL;
    clock_t start;
    double seconds;
    size_t l, index = 0, k;

    if (bytes == NULL) die("large input", "malloc failed");
    for (l = 0; l < lines; l++) memcpy(bytes + l * per_line, line, per_line);
    src.bytes = bytes;
    src.length = length;
    src.file_id = FILE_ID;

    start = clock();
    if (zy_tokens_open(src, &stream) != ZY_LEX_READY || stream == NULL)
        die("large input", "open did not return ZY_LEX_READY");
    for (l = 0; l < lines; l++) {
        const size_t b = l * per_line;
        const Exp want[4] = {
            TK_NAME(b, b + 1), TK_OP(ZY_OP_ASSIGN, b + 2, b + 3),
            TK_WHOLE(b + 4, b + 5), TK_NL(b + 5, b + 6),
        };
        for (k = 0; k < COUNT(want); k++, index++) {
            ZyToken taken = zy_tokens_advance(stream);
            if (!same(taken, want[k])) report("large input", index, "advance", want[k], taken);
        }
    }
    {
        const Exp eof = TK_EOF(length);
        ZyToken taken = zy_tokens_advance(stream);
        if (!same(taken, eof)) report("large input", index, "advance (EOF)", eof, taken);
    }
    seconds = (double)(clock() - start) / CLOCKS_PER_SEC;
    if (seconds > 10.0) die("large input", "tokenizing 200000 lines took more than 10 seconds");

    zy_tokens_close(stream);
    free(bytes);
}

/* ---------- 14: allocation failures ---------- */

static void test_allocation_failures(void) {
    /* Indentation, text, a bad token and enough lines to make the lexer grow. */
    static const char text[] =
        "func f\n"
        "    cycle x\n"
        "        show(x, \"a\", 'b', 12abc)\n"
        "    show(numbers[0])\n"
        "y = {\n"
        "    \"k\": [1, 2, 3]\n"
        "}\n"
        "z = 1.5e3 ?? 4\n";
    const size_t length = sizeof(text) - 1;
    char *bytes = malloc(length);
    ZySource src;
    size_t allowed, base;

    if (bytes == NULL) die("allocation failures", "malloc failed");
    memcpy(bytes, text, length);
    src.bytes = bytes;
    src.length = length;
    src.file_id = FILE_ID;
    base = zy_test_live_blocks();

    for (allowed = 0;; allowed++) {
        ZyTokenStream *stream = (ZyTokenStream *)(void *)&sentinel_byte;
        ZyLexStatus status;
        ZY_CHECK(allowed < 1000);
        zy_test_fail_after(allowed);
        status = zy_tokens_open(src, &stream);
        if (status == ZY_LEX_READY) {
            if (stream == NULL) die("allocation failures", "READY with NULL stream");
            zy_tokens_close(stream);
            break;
        }
        if (status != ZY_LEX_OOM) die("allocation failures", "expected ZY_LEX_OOM before success");
        if (stream != NULL) die("allocation failures", "*out must be NULL after ZY_LEX_OOM");
        if (zy_test_live_blocks() != base) die("allocation failures", "blocks leaked after ZY_LEX_OOM");
    }
    zy_test_fail_never();
    free(bytes);
}

void test_literals(void); /* test_literal.c */

int main(void) {
    zy_test_start();
    test_samples();
    test_empty_and_blank();
    test_comments();
    test_keywords_and_names();
    test_operators_and_delimiters();
    test_numbers();
    test_text_and_runes();
    test_errors();
    test_indentation();
    test_line_breaks_and_bytes();
    test_bad_arguments();
    test_large_input();
    test_allocation_failures();
    test_literals();

    zy_test_fail_never();
    ZY_CHECK(zy_test_live_blocks() == 0);
    puts("lexer tests passed");
    return EXIT_SUCCESS;
}
