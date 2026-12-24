#include "test.h"

#include <math.h>

static bool equal(ZyValue a, ZyValue b)
{
    bool forward;
    bool backward;
    CHECK(zy_value_equal(a, b, &forward) == ZY_VAL_OK);
    CHECK(zy_value_equal(b, a, &backward) == ZY_VAL_OK);
    CHECK(forward == backward);
    if (forward) {
        uint64_t x;
        uint64_t y;
        CHECK(zy_value_hash(a, &x) == ZY_VAL_OK && zy_value_hash(b, &y) == ZY_VAL_OK);
        CHECK(x == y);
    }
    return forward;
}

static bool truthy(ZyValue value)
{
    bool result;
    CHECK(zy_value_truthy(value, &result) == ZY_VAL_OK);
    return result;
}

void test_value(void)
{
    CHECK(((ZyValue){0}).tag == ZY_VALUE_NIL);

    CHECK(equal(zy_whole(1), zy_real(1.0)));
    CHECK(equal(zy_octet(7), zy_whole(7)) && equal(zy_octet(7), zy_real(7.0)));
    CHECK(equal(zy_real(0.0), zy_real(-0.0)) && equal(zy_whole(0), zy_real(-0.0)));
    CHECK(equal(zy_real(INFINITY), zy_real(INFINITY)));
    CHECK(!equal(zy_whole(1), zy_real(1.5)) && !equal(zy_whole(-1), zy_real(-1.5)));
    /* A double cannot hold these wholes, so rounding would make them equal. */
    CHECK(!equal(zy_whole(INT64_C(9007199254740993)), zy_real(9007199254740992.0)));
    CHECK(!equal(zy_whole(INT64_MAX), zy_real(9223372036854775808.0)));
    CHECK(equal(zy_whole(INT64_MIN), zy_real(-9223372036854775808.0)));

    CHECK(!equal(zy_logic(true), zy_whole(1)) && !equal(zy_logic(false), zy_nil()));
    CHECK(!equal(zy_rune('a'), zy_whole('a')) && !equal(zy_rune('a'), text("a")));
    CHECK(equal(zy_nil(), zy_nil()) && equal(zy_logic(true), zy_logic(true)));
    CHECK(equal(text("salom"), text("salom")) && equal(text(""), text("")));
    CHECK(!equal(text("salom"), text("salon")) && !equal(text("a"), text("ab")));
    CHECK(!zy_value_identical(text("a"), text("a")));
    CHECK(!zy_value_identical(zy_whole(1), zy_real(1.0)));

    ZyValue nan = zy_real(NAN);
    uint64_t hash = 42;
    CHECK(!equal(nan, nan) && zy_value_identical(nan, nan));
    CHECK(zy_value_hash(nan, &hash) == ZY_VAL_UNHASHABLE && hash == 42);

    ZyValue instance = object(ZY_OBJ_INSTANCE);
    CHECK(equal(instance, instance) && !equal(instance, object(ZY_OBJ_INSTANCE)));
    CHECK(!equal(instance, text("a")));

    ZyValue list = object(ZY_OBJ_LIST);
    bool result = true;
    CHECK(equal(list, zy_nil()) == false && equal(list, object(ZY_OBJ_MAP)) == false);
    CHECK(zy_value_equal(list, list, &result) == ZY_VAL_OK && result);
    CHECK(zy_value_equal(list, object(ZY_OBJ_LIST), &result) == ZY_VAL_UNSUPPORTED);
    CHECK(zy_value_hash(list, &hash) == ZY_VAL_UNHASHABLE);
    CHECK(zy_value_hash(object(ZY_OBJ_TUPLE), &hash) == ZY_VAL_UNSUPPORTED);
    CHECK(zy_value_truthy(list, &result) == ZY_VAL_UNSUPPORTED);

    CHECK(!truthy(zy_nil()) && !truthy(zy_logic(false)) && !truthy(zy_whole(0)));
    CHECK(!truthy(zy_real(-0.0)) && !truthy(zy_octet(0)) && !truthy(text("")));
    CHECK(truthy(zy_logic(true)) && truthy(zy_whole(-1)) && truthy(zy_real(0.1)));
    CHECK(truthy(text("0")) && truthy(zy_rune(0)) && truthy(instance));

    ZyValue one = zy_whole(1);
    ZyValue same = zy_real(1.0);
    CHECK(zy_value_item_equal(&one, &same) && !zy_value_item_equal(&one, &nan));
    CHECK(zy_value_item_hash(&one, &hash) && !zy_value_item_hash(&nan, &hash));
    CHECK(!zy_value_item_hash(&list, &hash));
}
