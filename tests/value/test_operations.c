#include "test.h"
#include "zyron/operations.h"

#include <math.h>

static ZyValue run(ZyBinary op, ZyValue a, ZyValue b)
{
    ZyValue out;
    CHECK(zy_value_binary(heap, op, a, b, &out) == ZY_VAL_OK);
    return out;
}

/* Also checks that a failed operation leaves the output alone. */
static ZyValueStatus fails(ZyBinary op, ZyValue a, ZyValue b)
{
    ZyValue out = zy_whole(77);
    ZyValueStatus status = zy_value_binary(heap, op, a, b, &out);
    CHECK(status != ZY_VAL_OK && zy_value_identical(out, zy_whole(77)));
    return status;
}

#define WHOLE(op, a, b, expected) \
    CHECK(zy_value_identical(run(op, zy_whole(a), zy_whole(b)), zy_whole(expected)))
#define REAL(op, a, b, expected) \
    CHECK(zy_value_identical(run(op, zy_real(a), zy_real(b)), zy_real(expected)))
/* Two whole operands, a real result. */
#define DIVIDES(a, b, expected) \
    CHECK(zy_value_identical(run(ZY_BINARY_DIV, zy_whole(a), zy_whole(b)), zy_real(expected)))
#define POWER(a, b, expected) \
    CHECK(zy_value_identical(run(ZY_BINARY_POW, zy_whole(a), zy_whole(b)), zy_real(expected)))
#define FAILS(op, a, b, status) CHECK(fails(op, zy_whole(a), zy_whole(b)) == (status))
#define HOLDS(op, a, b) CHECK(run(op, a, b).as.logic)

void test_operations(void)
{
    WHOLE(ZY_BINARY_ADD, 10, 20, 30);
    WHOLE(ZY_BINARY_ADD, INT64_MAX, INT64_MIN, -1);
    FAILS(ZY_BINARY_ADD, INT64_MAX, 1, ZY_VAL_OVERFLOW);
    FAILS(ZY_BINARY_ADD, INT64_MIN, -1, ZY_VAL_OVERFLOW);
    WHOLE(ZY_BINARY_SUB, -1, INT64_MIN, INT64_MAX);
    FAILS(ZY_BINARY_SUB, 0, INT64_MIN, ZY_VAL_OVERFLOW);
    FAILS(ZY_BINARY_SUB, INT64_MIN, 1, ZY_VAL_OVERFLOW);
    WHOLE(ZY_BINARY_MUL, INT64_MIN, 1, INT64_MIN);
    WHOLE(ZY_BINARY_MUL, 0, INT64_MIN, 0);
    FAILS(ZY_BINARY_MUL, INT64_MIN, -1, ZY_VAL_OVERFLOW);
    FAILS(ZY_BINARY_MUL, -1, INT64_MIN, ZY_VAL_OVERFLOW);
    FAILS(ZY_BINARY_MUL, INT64_C(4294967296), INT64_C(2147483648), ZY_VAL_OVERFLOW);

    CHECK(zy_value_identical(run(ZY_BINARY_DIV, zy_whole(10), zy_whole(4)), zy_real(2.5)));
    /* Rounded once, from the exact quotient: neither operand fits in a real. */
    DIVIDES(INT64_C(9007199254740993), INT64_C(9007199254740993), 1.0);
    DIVIDES(INT64_C(9007199254740993), INT64_C(9007199254740992), 1.0);
    DIVIDES(INT64_C(9007199254740993), 3, 3002399751580331.0);
    DIVIDES(INT64_C(-9007199254740993), 3, -3002399751580331.0);
    DIVIDES(INT64_MAX, INT64_MIN, -1.0);
    DIVIDES(INT64_MIN, INT64_MIN, 1.0);
    DIVIDES(INT64_MIN, -1, 9223372036854775808.0);
    DIVIDES(1, INT64_MIN, -0x1p-63);
    DIVIDES(0, INT64_MIN, -0.0);
    WHOLE(ZY_BINARY_FLOOR, 10, 4, 2);
    WHOLE(ZY_BINARY_FLOOR, -7, 2, -4);
    WHOLE(ZY_BINARY_FLOOR, 7, -2, -4);
    WHOLE(ZY_BINARY_FLOOR, -7, -2, 3);
    WHOLE(ZY_BINARY_MOD, 10, 3, 1);
    WHOLE(ZY_BINARY_MOD, -7, 2, 1);
    WHOLE(ZY_BINARY_MOD, 7, -2, -1);
    WHOLE(ZY_BINARY_MOD, INT64_MIN, -1, 0);
    FAILS(ZY_BINARY_FLOOR, INT64_MIN, -1, ZY_VAL_OVERFLOW);
    FAILS(ZY_BINARY_DIV, 1, 0, ZY_VAL_ZERO_DIVIDE);
    FAILS(ZY_BINARY_FLOOR, 1, 0, ZY_VAL_ZERO_DIVIDE);
    FAILS(ZY_BINARY_MOD, 1, 0, ZY_VAL_ZERO_DIVIDE);
    CHECK(fails(ZY_BINARY_DIV, zy_real(1.0), zy_real(-0.0)) == ZY_VAL_ZERO_DIVIDE);
    CHECK(fails(ZY_BINARY_MOD, zy_real(1.0), zy_whole(0)) == ZY_VAL_ZERO_DIVIDE);
    REAL(ZY_BINARY_FLOOR, -7.5, 2.0, -4.0);
    REAL(ZY_BINARY_MOD, -7.5, 2.0, 0.5);
    REAL(ZY_BINARY_MOD, 7.5, -2.0, -0.5);

    WHOLE(ZY_BINARY_POW, 2, 3, 8);
    WHOLE(ZY_BINARY_POW, 0, 0, 1);
    WHOLE(ZY_BINARY_POW, -2, 63, INT64_MIN);
    WHOLE(ZY_BINARY_POW, -1, INT64_MAX, -1);
    FAILS(ZY_BINARY_POW, 2, 63, ZY_VAL_OVERFLOW);
    FAILS(ZY_BINARY_POW, 3, INT64_MAX, ZY_VAL_OVERFLOW);
    FAILS(ZY_BINARY_POW, 0, -1, ZY_VAL_ZERO_DIVIDE);
    CHECK(zy_value_identical(run(ZY_BINARY_POW, zy_whole(2), zy_whole(-2)), zy_real(0.25)));

    /* These exponents are odd, but the nearest real is even. */
    POWER(-1, INT64_C(-9007199254740993), -1.0);
    POWER(-1, INT64_MIN + 1, -1.0);
    POWER(-2, INT64_C(-9007199254740993), -0.0);
    POWER(-1, INT64_MIN, 1.0);
    POWER(-1, INT64_C(-9007199254740994), 1.0);
    POWER(1, INT64_C(-9007199254740993), 1.0);
    POWER(-2, -3, -0.125);
    POWER(-2, -2, 0.25);

    /* A negative base needs an integral exponent: there are no complex numbers. */
    CHECK(fails(ZY_BINARY_POW, zy_real(-8.0), zy_real(0.5)) == ZY_VAL_BAD_VALUE);
    CHECK(fails(ZY_BINARY_POW, zy_whole(-8), zy_real(-0.5)) == ZY_VAL_BAD_VALUE);
    CHECK(fails(ZY_BINARY_POW, zy_real(-INFINITY), zy_real(0.5)) == ZY_VAL_BAD_VALUE);
    CHECK(fails(ZY_BINARY_POW, zy_real(-0.0), zy_real(-0.5)) == ZY_VAL_ZERO_DIVIDE);
    REAL(ZY_BINARY_POW, -8.0, 3.0, -512.0);
    REAL(ZY_BINARY_POW, -2.0, -1.0, -0.5);
    REAL(ZY_BINARY_POW, -2.0, INFINITY, INFINITY);
    REAL(ZY_BINARY_POW, -0.0, 0.5, 0.0);
    CHECK(isnan(run(ZY_BINARY_POW, zy_real(NAN), zy_real(0.5)).as.real));

    /* octet widens to whole in arithmetic and in bitwise operations. */
    CHECK(zy_value_identical(run(ZY_BINARY_SHL, zy_octet(255), zy_octet(8)), zy_whole(65280)));
    CHECK(zy_value_identical(run(ZY_BINARY_AND, zy_octet(255), zy_whole(-1)), zy_whole(255)));
    CHECK(zy_value_identical(run(ZY_BINARY_SUB, zy_octet(0), zy_octet(1)), zy_whole(-1)));

    WHOLE(ZY_BINARY_AND, 5, 3, 1);
    WHOLE(ZY_BINARY_OR, 5, 3, 7);
    WHOLE(ZY_BINARY_XOR, 5, 3, 6);
    WHOLE(ZY_BINARY_SHL, 5, 1, 10);
    WHOLE(ZY_BINARY_SHL, -1, 63, INT64_MIN);
    WHOLE(ZY_BINARY_SHL, 0, 63, 0);
    WHOLE(ZY_BINARY_SHR, 5, 1, 2);
    WHOLE(ZY_BINARY_SHR, -5, 1, -3);
    WHOLE(ZY_BINARY_SHR, INT64_MIN, 63, -1);
    WHOLE(ZY_BINARY_SHR, -5, 0, -5);
    FAILS(ZY_BINARY_SHL, INT64_MIN, 1, ZY_VAL_OVERFLOW);
    FAILS(ZY_BINARY_SHR, 1, 64, ZY_VAL_BAD_SHIFT);
    FAILS(ZY_BINARY_SHL, 1, 63, ZY_VAL_OVERFLOW);
    FAILS(ZY_BINARY_SHL, 1, 64, ZY_VAL_BAD_SHIFT);
    FAILS(ZY_BINARY_SHR, 1, -1, ZY_VAL_BAD_SHIFT);
    CHECK(fails(ZY_BINARY_AND, zy_real(1.0), zy_whole(1)) == ZY_VAL_BAD_TYPE);

    /* Mixed operands: octet widens to whole, whole to real. */
    CHECK(zy_value_identical(run(ZY_BINARY_ADD, zy_octet(255), zy_octet(1)), zy_whole(256)));
    CHECK(zy_value_identical(run(ZY_BINARY_ADD, zy_octet(1), zy_real(0.5)), zy_real(1.5)));
    CHECK(fails(ZY_BINARY_ADD, zy_logic(true), zy_whole(1)) == ZY_VAL_BAD_TYPE);
    CHECK(fails(ZY_BINARY_ADD, zy_nil(), zy_whole(1)) == ZY_VAL_BAD_TYPE);
    CHECK(fails(ZY_BINARY_ADD, text("a"), zy_whole(1)) == ZY_VAL_BAD_TYPE);
    CHECK(fails(ZY_BINARY_MUL, text("a"), text("b")) == ZY_VAL_BAD_TYPE);

    HOLDS(ZY_BINARY_LT, zy_whole(1), zy_real(1.5));
    HOLDS(ZY_BINARY_GT, zy_real(1.5), zy_whole(1));
    HOLDS(ZY_BINARY_LE, zy_whole(2), zy_real(2.0));
    HOLDS(ZY_BINARY_GE, zy_whole(INT64_MAX), zy_real(-INFINITY));
    HOLDS(ZY_BINARY_LT, zy_whole(INT64_MAX), zy_real(INFINITY));
    HOLDS(ZY_BINARY_LT, text("a"), text("ab"));
    HOLDS(ZY_BINARY_GT, text("\xD1\x8F"), text("z"));
    HOLDS(ZY_BINARY_LT, zy_rune('a'), zy_rune('b'));
    HOLDS(ZY_BINARY_NE, zy_real(NAN), zy_real(NAN));
    HOLDS(ZY_BINARY_NE, zy_logic(true), zy_whole(1));
    CHECK(!run(ZY_BINARY_LE, zy_real(NAN), zy_whole(1)).as.logic);
    CHECK(!run(ZY_BINARY_GE, zy_whole(1), zy_real(NAN)).as.logic);
    CHECK(fails(ZY_BINARY_LT, zy_logic(false), zy_logic(true)) == ZY_VAL_BAD_TYPE);
    CHECK(fails(ZY_BINARY_LT, text("a"), zy_whole(1)) == ZY_VAL_BAD_TYPE);

    ZyValue out = zy_whole(77);
    CHECK(zy_value_unary(ZY_UNARY_MINUS, zy_whole(INT64_MIN), &out) == ZY_VAL_OVERFLOW);
    CHECK(zy_value_unary(ZY_UNARY_MINUS, zy_logic(true), &out) == ZY_VAL_BAD_TYPE);
    CHECK(zy_value_unary(ZY_UNARY_INVERT, zy_real(1.0), &out) == ZY_VAL_BAD_TYPE);
    CHECK(zy_value_identical(out, zy_whole(77)));
    CHECK(zy_value_unary(ZY_UNARY_INVERT, zy_whole(5), &out) == ZY_VAL_OK);
    CHECK(zy_value_identical(out, zy_whole(-6)));
    CHECK(zy_value_unary(ZY_UNARY_MINUS, zy_real(0.0), &out) == ZY_VAL_OK);
    CHECK(zy_value_identical(out, zy_real(-0.0)));
    CHECK(zy_value_unary(ZY_UNARY_PLUS, zy_octet(5), &out) == ZY_VAL_OK);
    CHECK(zy_value_identical(out, zy_whole(5)));
    CHECK(zy_value_unary(ZY_UNARY_NOT, zy_nil(), &out) == ZY_VAL_OK);
    CHECK(zy_value_identical(out, zy_logic(true)));
}
