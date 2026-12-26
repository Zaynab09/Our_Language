#include "test.h"
#include "zyron/conversion.h"

#include <math.h>

typedef ZyValueStatus (*Convert)(ZyValue value, ZyValue *out);

static bool gives(Convert convert, ZyValue value, ZyValue expected)
{
    ZyValue out;
    return convert(value, &out) == ZY_VAL_OK && zy_value_identical(out, expected);
}

/* Also checks that a failed conversion leaves the output alone. */
static bool fails(Convert convert, ZyValue value, ZyValueStatus expected)
{
    ZyValue out = zy_whole(77);
    return convert(value, &out) == expected && zy_value_identical(out, zy_whole(77));
}

void test_conversion(void)
{
    /* Approved by Zaynab. */
    CHECK(gives(zy_to_whole, zy_real(3.7), zy_whole(3)));
    CHECK(gives(zy_to_whole, zy_real(-3.7), zy_whole(-3)));
    CHECK(gives(zy_to_whole, text("123"), zy_whole(123)));
    CHECK(fails(zy_to_whole, text("abc"), ZY_VAL_BAD_VALUE));

    CHECK(gives(zy_to_whole, zy_whole(5), zy_whole(5)));
    CHECK(gives(zy_to_whole, zy_octet(255), zy_whole(255)));
    CHECK(gives(zy_to_whole, zy_real(-0.9), zy_whole(0)));
    CHECK(gives(zy_to_whole, text("-42"), zy_whole(-42)));
    CHECK(gives(zy_to_whole, text("+007"), zy_whole(7)) && gives(zy_to_whole, text("-0"), zy_whole(0)));

    /* Range limits: 2^63 does not fit, the nearest smaller real does. */
    CHECK(gives(zy_to_whole, text("9223372036854775807"), zy_whole(INT64_MAX)));
    CHECK(gives(zy_to_whole, text("-9223372036854775808"), zy_whole(INT64_MIN)));
    CHECK(fails(zy_to_whole, text("9223372036854775808"), ZY_VAL_OVERFLOW));
    CHECK(fails(zy_to_whole, text("-9223372036854775809"), ZY_VAL_OVERFLOW));
    CHECK(fails(zy_to_whole, text("100000000000000000000000"), ZY_VAL_OVERFLOW));
    CHECK(fails(zy_to_whole, zy_real(9223372036854775808.0), ZY_VAL_OVERFLOW));
    CHECK(gives(zy_to_whole, zy_real(9223372036854774784.0), zy_whole(INT64_C(9223372036854774784))));
    CHECK(gives(zy_to_whole, zy_real(-9223372036854775808.0), zy_whole(INT64_MIN)));
    CHECK(fails(zy_to_whole, zy_real(-9223372036854777856.0), ZY_VAL_OVERFLOW));
    CHECK(fails(zy_to_whole, zy_real(INFINITY), ZY_VAL_OVERFLOW));
    CHECK(fails(zy_to_whole, zy_real(-INFINITY), ZY_VAL_OVERFLOW));
    CHECK(fails(zy_to_whole, zy_real(NAN), ZY_VAL_BAD_VALUE));

    static const char *const not_whole[] = {
        "", "-", "+", " 1", "1 ", "1_000", "3.7", "1e3", "0x10", "--1", "12a", "99999999999999999999x"
    };
    for (size_t i = 0; i < sizeof not_whole / sizeof not_whole[0]; i++) {
        CHECK(fails(zy_to_whole, text(not_whole[i]), ZY_VAL_BAD_VALUE));
    }

    CHECK(gives(zy_to_real, zy_whole(5), zy_real(5.0)) && gives(zy_to_real, zy_real(0.5), zy_real(0.5)));
    CHECK(gives(zy_to_real, zy_octet(5), zy_real(5.0)));
    CHECK(gives(zy_to_real, text("3.7"), zy_real(3.7)) && gives(zy_to_real, text("-12"), zy_real(-12.0)));
    CHECK(gives(zy_to_real, text("1.5e-3"), zy_real(0.0015)) && gives(zy_to_real, text("1e+16"), zy_real(1e16)));
    CHECK(gives(zy_to_real, text("1e-999"), zy_real(0.0)));
    CHECK(fails(zy_to_real, text("1e999"), ZY_VAL_OVERFLOW));
    CHECK(fails(zy_to_real, text("-1e999"), ZY_VAL_OVERFLOW));
    static const char *const not_real[] = {
        "", "abc", ".5", "1.", "1.e5", "1e", "1e+", " 1.0", "1.0 ", "inf", "nan", "0x1p3", "1,5", "1.0.0"
    };
    for (size_t i = 0; i < sizeof not_real / sizeof not_real[0]; i++) {
        CHECK(fails(zy_to_real, text(not_real[i]), ZY_VAL_BAD_VALUE));
    }

    /* A zero byte inside a text must not hide what follows it. */
    ZyValue hidden;
    CHECK(zy_text_new(heap, "12\0x", 4, &hidden) == ZY_VAL_OK);
    CHECK(fails(zy_to_whole, hidden, ZY_VAL_BAD_VALUE) && fails(zy_to_real, hidden, ZY_VAL_BAD_VALUE));

    const ZyValue wrong[] = {zy_nil(), zy_logic(true), zy_rune('1'), object(ZY_OBJ_LIST)};
    for (size_t i = 0; i < sizeof wrong / sizeof wrong[0]; i++) {
        CHECK(fails(zy_to_whole, wrong[i], ZY_VAL_BAD_TYPE));
        CHECK(fails(zy_to_real, wrong[i], ZY_VAL_BAD_TYPE));
    }
}
