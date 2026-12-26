#include "zyron/conversion.h"

#include "number.h"
#include "zyron/text.h"

#include <math.h>
#include <stdlib.h>

static bool is_digit(char c)
{
    return c >= '0' && c <= '9';
}

static const char *skip_sign(const char *s)
{
    return *s == '+' || *s == '-' ? s + 1 : s;
}

/* Returns s itself when there is no digit. Stops at the final zero. */
static const char *skip_digits(const char *s)
{
    while (is_digit(*s)) {
        s++;
    }
    return s;
}

static ZyValueStatus parse_whole(const ZyText *text, ZyValue *out)
{
    const char *digits = skip_sign(text->bytes);
    const char *end = skip_digits(digits);
    if (end == digits || end != text->bytes + text->length) {
        return ZY_VAL_BAD_VALUE;
    }
    /* Collect a negative number: INT64_MIN has no positive counterpart. */
    int64_t result = 0;
    for (const char *s = digits; s < end; s++) {
        int digit = *s - '0';
        if (result < (INT64_MIN + digit) / 10) {
            return ZY_VAL_OVERFLOW;
        }
        result = result * 10 - digit;
    }
    if (text->bytes[0] != '-') {
        if (result == INT64_MIN) {
            return ZY_VAL_OVERFLOW;
        }
        result = -result;
    }
    *out = zy_whole(result);
    return ZY_VAL_OK;
}

/* strtod alone would also accept spaces, hexadecimal, inf and nan. */
static bool is_real_literal(const ZyText *text)
{
    const char *digits = skip_sign(text->bytes);
    const char *s = skip_digits(digits);
    if (s == digits) {
        return false;
    }
    if (*s == '.') {
        const char *fraction = s + 1;
        s = skip_digits(fraction);
        if (s == fraction) {
            return false;
        }
    }
    if (*s == 'e') {
        const char *exponent = skip_sign(s + 1);
        s = skip_digits(exponent);
        if (s == exponent) {
            return false;
        }
    }
    return s == text->bytes + text->length;
}

ZyValueStatus zy_to_whole(ZyValue value, ZyValue *out)
{
    if (value.tag == ZY_VALUE_WHOLE) {
        *out = value;
        return ZY_VAL_OK;
    }
    if (value.tag == ZY_VALUE_OCTET) {
        *out = zy_whole(value.as.octet);
        return ZY_VAL_OK;
    }
    if (value.tag == ZY_VALUE_REAL) {
        int64_t whole;
        if (isnan(value.as.real)) {
            return ZY_VAL_BAD_VALUE;
        }
        if (!zy_real_to_whole(trunc(value.as.real), &whole)) {
            return ZY_VAL_OVERFLOW;
        }
        *out = zy_whole(whole);
        return ZY_VAL_OK;
    }
    return zy_is_text(value) ? parse_whole(zy_text_view(value), out) : ZY_VAL_BAD_TYPE;
}

ZyValueStatus zy_to_real(ZyValue value, ZyValue *out)
{
    if (value.tag == ZY_VALUE_REAL) {
        *out = value;
        return ZY_VAL_OK;
    }
    if (value.tag == ZY_VALUE_WHOLE || value.tag == ZY_VALUE_OCTET) {
        *out = zy_real(value.tag == ZY_VALUE_WHOLE ? (double)value.as.whole : value.as.octet);
        return ZY_VAL_OK;
    }
    if (!zy_is_text(value)) {
        return ZY_VAL_BAD_TYPE;
    }
    const ZyText *text = zy_text_view(value);
    if (!is_real_literal(text)) {
        return ZY_VAL_BAD_VALUE;
    }
    double real = strtod(text->bytes, NULL);
    if (isinf(real)) {
        return ZY_VAL_OVERFLOW;
    }
    *out = zy_real(real);
    return ZY_VAL_OK;
}
