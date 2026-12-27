/* Tests for include/lexer/literal.h. Called from main in test_lexer.c. */
#include <stdbool.h>
#include <string.h>

#include "lexer/literal.h"
#include "support/check.h"

enum { FILE_ID = 9, PREFIX = 4, UNTOUCHED = 77 };

/* Exact-size heap copies of "x = " + literal, so ASan sees any overread. */
static ZySource source_of(const char *literal, size_t size) {
    char *bytes = malloc(PREFIX + size);
    ZY_CHECK(bytes != NULL);
    memcpy(bytes, "x = ", PREFIX);
    memcpy(bytes + PREFIX, literal, size);
    return (ZySource){bytes, PREFIX + size, FILE_ID};
}
static void release(ZySource source) { free((void *)(uintptr_t)source.bytes); }
static ZySourceSpan whole(ZySource source) {
    return (ZySourceSpan){FILE_ID, PREFIX, source.length};
}

/* The span the Lexer gives, which must be one token of that kind. */
static ZySourceSpan token_of(ZySource source, ZyTokenKind kind) {
    ZyTokenStream *stream = NULL;
    ZY_CHECK(zy_tokens_open(source, &stream) == ZY_LEX_READY);
    ZyToken token = zy_tokens_peek(stream, 2);
    zy_tokens_close(stream);
    ZY_CHECK(token.kind == kind && token.span.begin == PREFIX && token.span.end == source.length);
    return token.span;
}

static void check_bad(ZySourceSpan bad, size_t begin, size_t end) {
    ZY_CHECK(bad.file_id == FILE_ID && bad.begin == PREFIX + begin && bad.end == PREFIX + end);
}

static void good_text(const char *literal, size_t size, const char *want, size_t want_size) {
    ZySource source = source_of(literal, size);
    char *buffer = size == 2 ? NULL : malloc(size - 2);
    size_t length = UNTOUCHED;
    ZySourceSpan bad = {UNTOUCHED, 0, 0};
    ZY_CHECK(size == 2 || buffer != NULL);
    ZY_CHECK(zy_literal_text(source, token_of(source, ZY_T_TEXT), buffer, &length, &bad)
             == ZY_LITERAL_OK);
    ZY_CHECK(length == want_size && (length == 0 || memcmp(buffer, want, length) == 0));
    ZY_CHECK(bad.file_id == UNTOUCHED);
    free(buffer);
    release(source);
}

/* begin and end count from the opening quote. */
static void bad_text(const char *literal, size_t size, ZyLiteralStatus want,
                     size_t begin, size_t end) {
    ZySource source = source_of(literal, size);
    char *buffer = malloc(size - 2);
    size_t length = UNTOUCHED;
    ZySourceSpan bad = {0};
    ZY_CHECK(buffer != NULL);
    ZY_CHECK(zy_literal_text(source, whole(source), buffer, &length, &bad) == want);
    check_bad(bad, begin, end);
    ZY_CHECK(zy_literal_text(source, whole(source), buffer, &length, NULL) == want);
    ZY_CHECK(length == UNTOUCHED);
    free(buffer);
    release(source);
}

static void good_rune(const char *literal, size_t size, uint32_t want) {
    ZySource source = source_of(literal, size);
    uint32_t code = UNTOUCHED;
    ZY_CHECK(zy_literal_rune(source, token_of(source, ZY_T_RUNE), &code, NULL) == ZY_LITERAL_OK);
    ZY_CHECK(code == want);
    release(source);
}

static void bad_rune(const char *literal, size_t size, ZyLiteralStatus want,
                     size_t begin, size_t end) {
    ZySource source = source_of(literal, size);
    uint32_t code = UNTOUCHED;
    ZySourceSpan bad = {0};
    ZY_CHECK(zy_literal_rune(source, whole(source), &code, &bad) == want && code == UNTOUCHED);
    check_bad(bad, begin, end);
    ZY_CHECK(zy_literal_rune(source, whole(source), &code, NULL) == want);
    release(source);
}

/* Arguments must be string literals: sizeof keeps zero bytes. */
#define GOOD_TEXT(lit, want) good_text((lit), sizeof(lit) - 1, (want), sizeof(want) - 1)
#define BAD_TEXT(lit, want, b, e) bad_text((lit), sizeof(lit) - 1, (want), (b), (e))
#define GOOD_RUNE(lit, want) good_rune((lit), sizeof(lit) - 1, (want))
#define BAD_RUNE(lit, want, b, e) bad_rune((lit), sizeof(lit) - 1, (want), (b), (e))

static void texts(void) {
    GOOD_TEXT("\"\"", "");
    GOOD_TEXT("\"ZYRON\"", "ZYRON");
    GOOD_TEXT("\"\\n\\t\\r\\0\\\"\\'\\\\\"", "\n\t\r\0\"'\\");
    GOOD_TEXT("\"a\\0b\"", "a\0b");           /* the length does not stop at \0 */
    GOOD_TEXT("\"a\0b\"", "a\0b");            /* a raw zero byte */
    GOOD_TEXT("\"\\\\n\"", "\\n");            /* a backslash, then n */
    GOOD_TEXT("\"it's >> 1\"", "it's >> 1");
    GOOD_TEXT("\"\xD0\x96\\n\xE2\x82\xAC\xF0\x9F\x98\x80\"",
              "\xD0\x96\n\xE2\x82\xAC\xF0\x9F\x98\x80");

    BAD_TEXT("\"ab\\q\"", ZY_LITERAL_BAD_ESCAPE, 3, 5);
    BAD_TEXT("\"\\u0041\"", ZY_LITERAL_BAD_ESCAPE, 1, 3);
    BAD_TEXT("\"\\N\"", ZY_LITERAL_BAD_ESCAPE, 1, 3);
    BAD_TEXT("\"a\\\xD0\x96\"", ZY_LITERAL_BAD_ESCAPE, 2, 5); /* the whole character */
    BAD_TEXT("\"a\\\"", ZY_LITERAL_BAD_ESCAPE, 2, 3);         /* no token looks like this */
    BAD_TEXT("\"\\q\xFF\"", ZY_LITERAL_BAD_ESCAPE, 1, 3);     /* the first error wins */
    BAD_TEXT("\"\xFF\\q\"", ZY_LITERAL_BAD_UTF8, 1, 2);
    BAD_TEXT("\"a\\\xFF\"", ZY_LITERAL_BAD_UTF8, 3, 4);
    BAD_TEXT("\"\xD0\x96\x80\"", ZY_LITERAL_BAD_UTF8, 3, 4);  /* stray continuation */
    BAD_TEXT("\"ab\xE2\x82\"", ZY_LITERAL_BAD_UTF8, 3, 4);    /* cut off by the quote */
    BAD_TEXT("\"\xC0\x80\"", ZY_LITERAL_BAD_UTF8, 1, 2);      /* overlong */
    BAD_TEXT("\"\xED\xA0\x80\"", ZY_LITERAL_BAD_UTF8, 1, 2);  /* surrogate */
    BAD_TEXT("\"\xF4\x90\x80\x80\"", ZY_LITERAL_BAD_UTF8, 1, 2);
}

static void runes(void) {
    GOOD_RUNE("'Z'", 'Z');
    GOOD_RUNE("'\"'", '"');
    GOOD_RUNE("'\\0'", 0);
    GOOD_RUNE("'\\n'", '\n');
    GOOD_RUNE("'\\''", '\'');
    GOOD_RUNE("'\\\\'", '\\');
    GOOD_RUNE("'\xD0\x96'", 0x416);
    BAD_RUNE("''", ZY_LITERAL_BAD_RUNE, 0, 2);
    BAD_RUNE("'ab'", ZY_LITERAL_BAD_RUNE, 0, 4);
    BAD_RUNE("'\\nn'", ZY_LITERAL_BAD_RUNE, 0, 5);
    BAD_RUNE("'\\q'", ZY_LITERAL_BAD_ESCAPE, 1, 3);
    BAD_RUNE("'\\u0041'", ZY_LITERAL_BAD_ESCAPE, 1, 3);
    BAD_RUNE("'\xED\xA0\x80'", ZY_LITERAL_BAD_UTF8, 1, 2);
    BAD_RUNE("'\\\xFF'", ZY_LITERAL_BAD_UTF8, 2, 3);
}

static size_t encode(uint32_t code, char *out) {
    if (code < 0x80) return out[0] = (char)code, 1;
    size_t size = code < 0x800 ? 2 : code < 0x10000 ? 3 : 4;
    for (size_t i = size - 1; i > 0; i--, code >>= 6) out[i] = (char)(0x80 | (code & 0x3F));
    static const unsigned lead[] = {0, 0, 0xC0, 0xE0, 0xF0};
    out[0] = (char)(lead[size] | code);
    return size;
}

/* Each code point as a rune and as a text; surrogates must fail. */
static void every_code_point(void) {
    for (uint32_t want = 0; want <= 0x10FFFF; want++) {
        if (want == '\\') continue;
        char bytes[6], buffer[4];
        size_t size = encode(want, bytes + 1), length = 0;
        ZySource source = {bytes, size + 2, FILE_ID};
        ZySourceSpan span = {FILE_ID, 0, size + 2};
        bool surrogate = want >= 0xD800 && want <= 0xDFFF;
        ZyLiteralStatus expected = surrogate ? ZY_LITERAL_BAD_UTF8 : ZY_LITERAL_OK;
        uint32_t code = UNTOUCHED;
        bytes[0] = bytes[size + 1] = '\'';
        ZY_CHECK(zy_literal_rune(source, span, &code, NULL) == expected);
        ZY_CHECK(surrogate || code == want);
        bytes[0] = bytes[size + 1] = '"';
        ZY_CHECK(zy_literal_text(source, span, buffer, &length, NULL) == expected);
        ZY_CHECK(surrogate || (length == size && memcmp(buffer, bytes + 1, size) == 0));
    }
}

/* Exactly seven characters may follow a backslash. */
static void every_escape(void) {
    static const char names[] = "ntr0\"'\\", values[] = "\n\t\r\0\"'\\";
    for (int c = 0; c < 128; c++) {
        char rune[] = {'\'', '\\', (char)c, '\''};
        uint32_t code = UNTOUCHED;
        const char *name = memchr(names, c, sizeof names - 1);
        ZyLiteralStatus status = zy_literal_rune((ZySource){rune, 4, FILE_ID},
                                                 (ZySourceSpan){FILE_ID, 0, 4}, &code, NULL);
        if (name == NULL) ZY_CHECK(status == ZY_LITERAL_BAD_ESCAPE);
        else ZY_CHECK(status == ZY_LITERAL_OK && code == (uint32_t)values[name - names]);
    }
}

static void bad_arguments(void) {
    ZySource source = {"\"ab\" 'c'", 8, FILE_ID}, none = {NULL, 0, FILE_ID};
    ZySourceSpan text = {FILE_ID, 0, 4}, rune = {FILE_ID, 5, 8}, bad = {UNTOUCHED, 0, 0};
    const ZySourceSpan wrong[] = {
        {FILE_ID + 1, 0, 4}, {FILE_ID, 0, 3}, {FILE_ID, 0, 1}, {FILE_ID, 0, 0},
        {FILE_ID, 4, 0}, {FILE_ID, 5, 9}, {FILE_ID, 1, 4}, {FILE_ID, SIZE_MAX, SIZE_MAX}};
    char buffer[8];
    size_t length = UNTOUCHED;
    uint32_t code = UNTOUCHED;
    for (size_t i = 0; i < sizeof wrong / sizeof *wrong; i++) {
        ZY_CHECK(zy_literal_text(source, wrong[i], buffer, &length, &bad)
                 == ZY_LITERAL_BAD_ARGUMENT);
        ZY_CHECK(zy_literal_rune(source, wrong[i], &code, &bad) == ZY_LITERAL_BAD_ARGUMENT);
    }
    ZY_CHECK(zy_literal_text(source, rune, buffer, &length, &bad) == ZY_LITERAL_BAD_ARGUMENT);
    ZY_CHECK(zy_literal_rune(source, text, &code, &bad) == ZY_LITERAL_BAD_ARGUMENT);
    ZY_CHECK(zy_literal_text(source, text, NULL, &length, &bad) == ZY_LITERAL_BAD_ARGUMENT);
    ZY_CHECK(zy_literal_text(source, text, buffer, NULL, &bad) == ZY_LITERAL_BAD_ARGUMENT);
    ZY_CHECK(zy_literal_rune(source, rune, NULL, &bad) == ZY_LITERAL_BAD_ARGUMENT);
    ZY_CHECK(zy_literal_text(none, text, buffer, &length, &bad) == ZY_LITERAL_BAD_ARGUMENT);
    ZY_CHECK(length == UNTOUCHED && code == UNTOUCHED && bad.file_id == UNTOUCHED);
}

void test_literals(void);
void test_literals(void) {
    texts();
    runes();
    every_code_point();
    every_escape();
    bad_arguments();
}

#ifdef ZY_LITERAL_TEST_MAIN
int main(void) {
    test_literals();
    return EXIT_SUCCESS;
}
#endif
