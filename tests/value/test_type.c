#include "test.h"
#include "zyron/type.h"

static ZyValueStatus store(ZyType annotation, ZyValue value, ZyValue *out)
{
    *out = zy_whole(77);
    ZyValueStatus status = zy_type_coerce(annotation, value, out);
    CHECK(status == ZY_VAL_OK || zy_value_identical(*out, zy_whole(77)));
    return status;
}

void test_type(void)
{
    for (int i = ZY_TYPE_DYNAMIC; i <= ZY_TYPE_TASK; i++) {
        ZyType found;
        const char *name = zy_type_name((ZyType)i);
        CHECK(zy_type_from_name(name, strlen(name), &found) && found == (ZyType)i);
    }
    ZyType type = ZY_TYPE_TEXT;
    CHECK(!zy_type_from_name("Whole", 5, &type) && !zy_type_from_name("whol", 4, &type));
    CHECK(!zy_type_from_name("", 0, &type) && type == ZY_TYPE_TEXT);

    CHECK(zy_value_type(zy_nil()) == ZY_TYPE_NIL && zy_value_type(text("")) == ZY_TYPE_TEXT);
    for (int kind = ZY_OBJ_TEXT; kind < ZY_OBJ_CELL; kind++) {
        ZyValue value = object((ZyObjectKind)kind);
        CHECK(zy_value_type(value) != ZY_TYPE_DYNAMIC);
    }
    CHECK(zy_value_type(object(ZY_OBJ_TASK)) == ZY_TYPE_TASK);

    ZyValue out;
    CHECK(store(ZY_TYPE_WHOLE, zy_whole(20), &out) == ZY_VAL_OK);
    CHECK(zy_value_identical(out, zy_whole(20)));
    CHECK(store(ZY_TYPE_REAL, zy_whole(5), &out) == ZY_VAL_OK);
    CHECK(zy_value_identical(out, zy_real(5.0)));
    CHECK(store(ZY_TYPE_DYNAMIC, zy_nil(), &out) == ZY_VAL_OK && out.tag == ZY_VALUE_NIL);
    CHECK(store(ZY_TYPE_WHOLE, text("abc"), &out) == ZY_VAL_BAD_TYPE);
    CHECK(store(ZY_TYPE_WHOLE, zy_nil(), &out) == ZY_VAL_BAD_TYPE);
    CHECK(store(ZY_TYPE_WHOLE, zy_real(5.0), &out) == ZY_VAL_BAD_TYPE);
    CHECK(store(ZY_TYPE_WHOLE, zy_logic(true), &out) == ZY_VAL_BAD_TYPE);
    CHECK(store(ZY_TYPE_OCTET, zy_whole(5), &out) == ZY_VAL_BAD_TYPE);

    CHECK(zy_type_coerce_literal(ZY_TYPE_OCTET, zy_whole(255), &out) == ZY_VAL_OK);
    CHECK(zy_value_identical(out, zy_octet(255)));
    CHECK(zy_type_coerce_literal(ZY_TYPE_OCTET, zy_whole(256), &out) == ZY_VAL_OVERFLOW);
    CHECK(zy_type_coerce_literal(ZY_TYPE_OCTET, zy_whole(-1), &out) == ZY_VAL_OVERFLOW);
    CHECK(zy_type_coerce_literal(ZY_TYPE_TEXT, zy_whole(1), &out) == ZY_VAL_BAD_TYPE);

    CHECK(zy_type_check(ZY_TYPE_WHOLE, ZY_TYPE_WHOLE) == ZY_CHECK_ACCEPT);
    CHECK(zy_type_check(ZY_TYPE_DYNAMIC, ZY_TYPE_TEXT) == ZY_CHECK_ACCEPT);
    CHECK(zy_type_check(ZY_TYPE_WHOLE, ZY_TYPE_TEXT) == ZY_CHECK_REJECT);
    CHECK(zy_type_check(ZY_TYPE_WHOLE, ZY_TYPE_REAL) == ZY_CHECK_REJECT);
    CHECK(zy_type_check(ZY_TYPE_REAL, ZY_TYPE_WHOLE) == ZY_CHECK_RUNTIME);
    CHECK(zy_type_check(ZY_TYPE_WHOLE, ZY_TYPE_DYNAMIC) == ZY_CHECK_RUNTIME);
}
