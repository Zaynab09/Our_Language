#include "zyron/operations.h"

#include "number.h"
#include "zyron/text.h"

#include <math.h>
#include <string.h>

/* Signed overflow is undefined in C, so every check runs before the operation. */
static ZyValueStatus add_whole(int64_t a, int64_t b, int64_t *out)
{
    if (b > 0 ? a > INT64_MAX - b : a < INT64_MIN - b) {
        return ZY_VAL_OVERFLOW;
    }
    *out = a + b;
    return ZY_VAL_OK;
}

static ZyValueStatus sub_whole(int64_t a, int64_t b, int64_t *out)
{
    if (b > 0 ? a < INT64_MIN + b : a > INT64_MAX + b) {
        return ZY_VAL_OVERFLOW;
    }
    *out = a - b;
    return ZY_VAL_OK;
}

static ZyValueStatus mul_whole(int64_t a, int64_t b, int64_t *out)
{
    bool overflow = false;
    if (a > 0) {
        overflow = b > 0 ? a > INT64_MAX / b : b < INT64_MIN / a;
    } else if (a < 0) {
        overflow = b > 0 ? a < INT64_MIN / b : b != 0 && b < INT64_MAX / a;
    }
    if (overflow) {
        return ZY_VAL_OVERFLOW;
    }
    *out = a * b;
    return ZY_VAL_OK;
}

static ZyValueStatus pow_whole(int64_t base, int64_t exponent, int64_t *out)
{
    int64_t result = 1;
    for (;;) {
        if (exponent % 2 != 0 && mul_whole(result, base, &result) != ZY_VAL_OK) {
            return ZY_VAL_OVERFLOW;
        }
        exponent /= 2;
        if (exponent == 0) {
            *out = result;
            return ZY_VAL_OK;
        }
        /* The square is still needed, so its overflow is the result's too. */
        if (mul_whole(base, base, &base) != ZY_VAL_OK) {
            return ZY_VAL_OVERFLOW;
        }
    }
}

static uint64_t magnitude(int64_t a)
{
    return a < 0 ? 0 - (uint64_t)a : (uint64_t)a;
}

/* a / b rounded once. Converting the operands first would round large ones too. */
static double div_whole(int64_t a, int64_t b)
{
    uint64_t divisor = magnitude(b);
    uint64_t quotient = magnitude(a) / divisor;
    uint64_t rest = magnitude(a) % divisor;
    int exponent = 0;
    /* 55 bits: the 53 of a real, one to round by and one for the remainder.
     * rest < divisor <= 2^63, so doubling it cannot wrap. */
    while (rest != 0 && quotient < UINT64_C(1) << 54) {
        rest *= 2;
        quotient *= 2;
        if (rest >= divisor) {
            rest -= divisor;
            quotient++;
        }
        exponent--;
    }
    if (rest != 0) {
        quotient |= 1; /* above a tie, if it looks like one */
    }
    double result = ldexp((double)quotient, exponent);
    return (a < 0) != (b < 0) ? -result : result;
}

static int64_t shift_right(int64_t a, int64_t count)
{
    /* >> of a negative number is implementation-defined. */
    return a < 0 ? ~(~a >> count) : a >> count;
}

static ZyValueStatus shift_left(int64_t a, int64_t count, int64_t *out)
{
    if (a > INT64_MAX >> count || a < shift_right(INT64_MIN, count)) {
        return ZY_VAL_OVERFLOW;
    }
    if (count == 63) {
        *out = a == 0 ? 0 : INT64_MIN;
    } else {
        *out = a * (INT64_C(1) << count);
    }
    return ZY_VAL_OK;
}

static ZyValueStatus binary_whole(ZyBinary op, int64_t a, int64_t b, ZyValue *out)
{
    int64_t result = 0;
    ZyValueStatus status = ZY_VAL_OK;
    switch (op) {
    case ZY_BINARY_ADD: status = add_whole(a, b, &result); break;
    case ZY_BINARY_SUB: status = sub_whole(a, b, &result); break;
    case ZY_BINARY_MUL: status = mul_whole(a, b, &result); break;
    case ZY_BINARY_DIV:
        if (b == 0) {
            return ZY_VAL_ZERO_DIVIDE;
        }
        *out = zy_real(div_whole(a, b));
        return ZY_VAL_OK;
    case ZY_BINARY_FLOOR:
        if (b == 0) {
            return ZY_VAL_ZERO_DIVIDE;
        }
        if (a == INT64_MIN && b == -1) {
            return ZY_VAL_OVERFLOW;
        }
        result = a / b - (a % b != 0 && (a < 0) != (b < 0) ? 1 : 0);
        break;
    case ZY_BINARY_MOD:
        if (b == 0) {
            return ZY_VAL_ZERO_DIVIDE;
        }
        result = b == -1 ? 0 : a % b; /* INT64_MIN % -1 is undefined in C */
        if (result != 0 && (result < 0) != (b < 0)) {
            result += b;
        }
        break;
    case ZY_BINARY_POW:
        if (b < 0) {
            if (a == 0) {
                return ZY_VAL_ZERO_DIVIDE;
            }
            /* The sign comes from b itself: a large odd b becomes an even real. */
            double power = pow(fabs((double)a), (double)b);
            *out = zy_real(a < 0 && b % 2 != 0 ? -power : power);
            return ZY_VAL_OK;
        }
        status = pow_whole(a, b, &result);
        break;
    case ZY_BINARY_AND: result = a & b; break;
    case ZY_BINARY_OR: result = a | b; break;
    case ZY_BINARY_XOR: result = a ^ b; break;
    case ZY_BINARY_SHL:
    case ZY_BINARY_SHR:
        if (b < 0 || b > 63) {
            return ZY_VAL_BAD_SHIFT;
        }
        if (op == ZY_BINARY_SHR) {
            result = shift_right(a, b);
        } else {
            status = shift_left(a, b, &result);
        }
        break;
    default: return ZY_VAL_BAD_TYPE;
    }
    if (status == ZY_VAL_OK) {
        *out = zy_whole(result);
    }
    return status;
}

/* Remainder with the sign of the divisor; quotient is the matching floor. */
static double floor_divide(double a, double b, double *quotient)
{
    double mod = fmod(a, b);
    double div = (a - mod) / b;
    if (mod == 0.0) {
        mod = copysign(0.0, b);
    } else if ((mod < 0.0) != (b < 0.0)) {
        mod += b;
        div -= 1.0;
    }
    if (div == 0.0) {
        *quotient = copysign(0.0, a / b);
    } else {
        /* div is almost integral: round to the nearest integer. */
        double floored = floor(div);
        *quotient = div - floored > 0.5 ? floored + 1.0 : floored;
    }
    return mod;
}

static ZyValueStatus binary_real(ZyBinary op, double a, double b, ZyValue *out)
{
    double result = 0.0;
    switch (op) {
    case ZY_BINARY_ADD: result = a + b; break;
    case ZY_BINARY_SUB: result = a - b; break;
    case ZY_BINARY_MUL: result = a * b; break;
    case ZY_BINARY_DIV:
    case ZY_BINARY_FLOOR:
    case ZY_BINARY_MOD:
        if (b == 0.0) {
            return ZY_VAL_ZERO_DIVIDE;
        }
        if (op == ZY_BINARY_DIV) {
            result = a / b;
        } else {
            double quotient;
            double mod = floor_divide(a, b, &quotient);
            result = op == ZY_BINARY_MOD ? mod : quotient;
        }
        break;
    case ZY_BINARY_POW:
        if (a == 0.0 && b < 0.0) {
            return ZY_VAL_ZERO_DIVIDE;
        }
        if (a < 0.0 && isfinite(b) && trunc(b) != b) {
            return ZY_VAL_BAD_VALUE; /* the result would be complex */
        }
        result = pow(a, b);
        break;
    default: return ZY_VAL_BAD_TYPE; /* bitwise */
    }
    *out = zy_real(result);
    return ZY_VAL_OK;
}

static ZyOrder order_bytes(const ZyText *a, const ZyText *b)
{
    size_t shared = a->length < b->length ? a->length : b->length;
    int order = memcmp(a->bytes, b->bytes, shared);
    if (order == 0 && a->length == b->length) {
        return ZY_ORDER_EQUAL;
    }
    return order < 0 || (order == 0 && a->length < b->length) ? ZY_ORDER_LESS
                                                              : ZY_ORDER_GREATER;
}

static ZyValueStatus compare(ZyBinary op, ZyValue a, ZyValue b, ZyValue *out)
{
    ZyOrder order;
    if (zy_is_number(a) && zy_is_number(b)) {
        order = zy_number_compare(a, b);
    } else if (zy_is_text(a) && zy_is_text(b)) {
        /* Byte order of UTF-8 is the order of code points. */
        order = order_bytes(zy_text_view(a), zy_text_view(b));
    } else if (a.tag == ZY_VALUE_RUNE && b.tag == ZY_VALUE_RUNE) {
        order = zy_number_compare(zy_whole(a.as.rune), zy_whole(b.as.rune));
    } else {
        return ZY_VAL_BAD_TYPE;
    }
    bool result;
    switch (op) {
    case ZY_BINARY_LT: result = order == ZY_ORDER_LESS; break;
    case ZY_BINARY_LE: result = order == ZY_ORDER_LESS || order == ZY_ORDER_EQUAL; break;
    case ZY_BINARY_GT: result = order == ZY_ORDER_GREATER; break;
    default: result = order == ZY_ORDER_GREATER || order == ZY_ORDER_EQUAL; break;
    }
    *out = zy_logic(result);
    return ZY_VAL_OK;
}

static double to_real(ZyValue value)
{
    return value.tag == ZY_VALUE_REAL ? value.as.real : (double)value.as.whole;
}

static ZyValue widen_octet(ZyValue value)
{
    return value.tag == ZY_VALUE_OCTET ? zy_whole(value.as.octet) : value;
}

ZyValueStatus zy_value_binary(ZyHeap *heap, ZyBinary op, ZyValue a, ZyValue b, ZyValue *out)
{
    if (op == ZY_BINARY_EQ || op == ZY_BINARY_NE) {
        bool equal;
        ZyValueStatus status = zy_value_equal(a, b, &equal);
        if (status == ZY_VAL_OK) {
            *out = zy_logic(equal == (op == ZY_BINARY_EQ));
        }
        return status;
    }
    if (op == ZY_BINARY_LT || op == ZY_BINARY_LE || op == ZY_BINARY_GT || op == ZY_BINARY_GE) {
        return compare(op, a, b, out);
    }
    if (zy_is_number(a) && zy_is_number(b)) {
        a = widen_octet(a);
        b = widen_octet(b);
        if (a.tag == ZY_VALUE_WHOLE && b.tag == ZY_VALUE_WHOLE) {
            return binary_whole(op, a.as.whole, b.as.whole, out);
        }
        return binary_real(op, to_real(a), to_real(b), out);
    }
    if (op == ZY_BINARY_ADD) {
        return zy_text_concat(heap, a, b, out);
    }
    return ZY_VAL_BAD_TYPE;
}

ZyValueStatus zy_value_unary(ZyUnary op, ZyValue value, ZyValue *out)
{
    if (op == ZY_UNARY_NOT) {
        bool truthy;
        ZyValueStatus status = zy_value_truthy(value, &truthy);
        if (status == ZY_VAL_OK) {
            *out = zy_logic(!truthy);
        }
        return status;
    }
    value = widen_octet(value);
    if (value.tag == ZY_VALUE_REAL && op != ZY_UNARY_INVERT) {
        *out = op == ZY_UNARY_MINUS ? zy_real(-value.as.real) : value;
        return ZY_VAL_OK;
    }
    if (value.tag != ZY_VALUE_WHOLE) {
        return ZY_VAL_BAD_TYPE;
    }
    if (op == ZY_UNARY_MINUS) {
        if (value.as.whole == INT64_MIN) {
            return ZY_VAL_OVERFLOW;
        }
        value.as.whole = -value.as.whole;
    } else if (op == ZY_UNARY_INVERT) {
        value.as.whole = ~value.as.whole;
    }
    *out = value;
    return ZY_VAL_OK;
}
