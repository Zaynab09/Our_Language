#include "lexer/literal.h"

#include <stdbool.h>
#include <string.h>

#include "utf8.h"

/* One character of a literal as written: an escape or a UTF-8 character. */
typedef struct {
    size_t size;   /* bytes in the source */
    int escape;    /* the byte an escape stands for, or -1 */
    size_t bad, bad_size; /* where an error is, from the start of the unit */
} Unit;

static int escape_byte(unsigned char c) {
    switch (c) {
        case 'n': return '\n';
        case 't': return '\t';
        case 'r': return '\r';
        case '0': return '\0';
        case '"': case '\'': case '\\': return c;
        default: return -1;
    }
}

/* available is not 0. */
static ZyLiteralStatus read_unit(const unsigned char *s, size_t available, Unit *unit) {
    size_t skip = s[0] == '\\' ? 1 : 0;
    *unit = (Unit){.size = 1, .escape = -1, .bad = 0, .bad_size = 1};
    if (skip == available) return ZY_LITERAL_BAD_ESCAPE;
    size_t size = zy_utf8_size(s + skip, available - skip);
    if (size == 0) {
        unit->bad = skip;
        return ZY_LITERAL_BAD_UTF8;
    }
    unit->size = unit->bad_size = skip + size;
    if (skip == 0) return ZY_LITERAL_OK;
    unit->escape = escape_byte(s[1]);
    return unit->escape < 0 ? ZY_LITERAL_BAD_ESCAPE : ZY_LITERAL_OK;
}

static bool is_quoted(ZySource source, ZySourceSpan span, char quote) {
    return source.bytes != NULL && span.file_id == source.file_id
        && span.begin <= span.end && span.end <= source.length && span.end - span.begin >= 2
        && source.bytes[span.begin] == quote && source.bytes[span.end - 1] == quote;
}

static ZyLiteralStatus fail(ZyLiteralStatus status, ZySourceSpan *bad, uint32_t file_id,
                            size_t begin, size_t size) {
    if (bad != NULL) *bad = (ZySourceSpan){file_id, begin, begin + size};
    return status;
}

ZyLiteralStatus zy_literal_text(ZySource source, ZySourceSpan span, char *buffer,
                                size_t *length, ZySourceSpan *bad) {
    if (length == NULL || !is_quoted(source, span, '"')) return ZY_LITERAL_BAD_ARGUMENT;
    size_t end = span.end - 1, used = 0;
    if (buffer == NULL && span.begin + 1 != end) return ZY_LITERAL_BAD_ARGUMENT;
    Unit unit;
    for (size_t at = span.begin + 1; at < end; at += unit.size) {
        ZyLiteralStatus status =
            read_unit((const unsigned char *)source.bytes + at, end - at, &unit);
        if (status != ZY_LITERAL_OK)
            return fail(status, bad, span.file_id, at + unit.bad, unit.bad_size);
        if (unit.escape >= 0) {
            buffer[used++] = (char)unit.escape;
        } else {
            memcpy(buffer + used, source.bytes + at, unit.size);
            used += unit.size;
        }
    }
    *length = used;
    return ZY_LITERAL_OK;
}

ZyLiteralStatus zy_literal_rune(ZySource source, ZySourceSpan span, uint32_t *code,
                                ZySourceSpan *bad) {
    if (code == NULL || !is_quoted(source, span, '\'')) return ZY_LITERAL_BAD_ARGUMENT;
    size_t begin = span.begin + 1, size = span.end - 1 - begin;
    if (size == 0) return fail(ZY_LITERAL_BAD_RUNE, bad, span.file_id, span.begin, 2);
    const unsigned char *s = (const unsigned char *)source.bytes + begin;
    Unit unit;
    ZyLiteralStatus status = read_unit(s, size, &unit);
    if (status != ZY_LITERAL_OK)
        return fail(status, bad, span.file_id, begin + unit.bad, unit.bad_size);
    if (unit.size != size)
        return fail(ZY_LITERAL_BAD_RUNE, bad, span.file_id, span.begin, size + 2);
    if (unit.escape >= 0) {
        *code = (uint32_t)unit.escape;
        return ZY_LITERAL_OK;
    }
    /* The lead byte of a character of n > 1 bytes keeps 7 - n low bits. */
    uint32_t value = size == 1 ? s[0] : s[0] & (0x7Fu >> size);
    for (size_t i = 1; i < size; i++) value = value << 6 | (s[i] & 0x3Fu);
    *code = value;
    return ZY_LITERAL_OK;
}
