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
    /* These numbers are stored in .zybc files. */
    static const char *const wire[] = {
        "dynamic", "nil", "whole", "real", "logic", "text", "rune", "octet",
        "list", "tuple", "map", "set", "vector", "span", "callable", "instance",
        "iterator", "stream", "module", "fault", "task",
    };
    for (size_t i = 0; i < sizeof wire / sizeof *wire; i++) {
        CHECK(strcmp(zy_type_name((ZyType)i), wire[i]) == 0);
    }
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

    /* The VM tells functions, classes and bound methods apart by kind. */
    const ZyObjectKind callables[] = {ZY_OBJ_CALLABLE, ZY_OBJ_CLASS, ZY_OBJ_METHOD};
    for (size_t i = 0; i < 3; i++) {
        ZyValue value = object(callables[i]);
        ZyValue stored;
        bool same;
        uint64_t hash;
        CHECK(zy_object_kind(value) == callables[i] && zy_value_type(value) == ZY_TYPE_CALLABLE);
        CHECK(zy_type_coerce(ZY_TYPE_CALLABLE, value, &stored) == ZY_VAL_OK);
        CHECK(zy_type_coerce(ZY_TYPE_INSTANCE, value, &stored) == ZY_VAL_BAD_TYPE);
        CHECK(shows(value, "<callable>") && zy_value_hash(value, &hash) == ZY_VAL_OK);
        CHECK(zy_value_equal(value, object(callables[i]), &same) == ZY_VAL_OK && !same);
    }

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
