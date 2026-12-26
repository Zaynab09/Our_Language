#include "zyron/type_adapter.h"
#include "zyron/value_diagnostic.h"

#include <stdio.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); return false; } } while (0)

static bool test_type_bridge(void)
{
    static const ZyType expected[] = {
        ZY_TYPE_WHOLE, ZY_TYPE_REAL, ZY_TYPE_LOGIC, ZY_TYPE_TEXT,
        ZY_TYPE_RUNE, ZY_TYPE_OCTET, ZY_TYPE_NIL, ZY_TYPE_LIST,
        ZY_TYPE_TUPLE, ZY_TYPE_MAP, ZY_TYPE_SET, ZY_TYPE_VECTOR,
        ZY_TYPE_SPAN, ZY_TYPE_CALLABLE, ZY_TYPE_INSTANCE, ZY_TYPE_ITERATOR,
        ZY_TYPE_STREAM, ZY_TYPE_MODULE, ZY_TYPE_FAULT, ZY_TYPE_TASK, ZY_TYPE_DYNAMIC
    };
    for (size_t i = 0; i < sizeof(expected)/sizeof(expected[0]); ++i) {
        ZyType shared;
        CHECK(zy_meta_type_to_shared((ZyTypeKind)(i + 1), &shared));
        CHECK(shared == expected[i]);
    }
    ZyType shared = ZY_TYPE_NIL;
    CHECK(!zy_meta_type_to_shared(ZY_META_TYPE_INVALID, &shared));
    CHECK(!zy_meta_type_to_shared((ZyTypeKind)999, &shared));
    CHECK(shared == ZY_TYPE_NIL);
    CHECK(!zy_meta_type_to_shared(ZY_META_TYPE_REAL, NULL));
    return true;
}

static bool test_implicit_conversion(void)
{
    ZyValue out = zy_whole(99);
    CHECK(zy_meta_type_coerce(ZY_META_TYPE_REAL, zy_whole(5), false, &out) == ZY_VAL_OK);
    CHECK(out.tag == ZY_VALUE_REAL && out.as.real == 5.0);
    CHECK(zy_meta_type_coerce(ZY_META_TYPE_REAL, zy_whole(INT64_C(9007199254740993)), false, &out) == ZY_VAL_OK);
    CHECK(out.tag == ZY_VALUE_REAL && out.as.real == 9007199254740992.0);
    CHECK(zy_meta_type_coerce(ZY_META_TYPE_REAL, zy_whole(INT64_MIN), false, &out) == ZY_VAL_OK);
    CHECK(out.as.real == -0x1p63);
    CHECK(zy_meta_type_coerce(ZY_META_TYPE_REAL, zy_whole(INT64_MAX), false, &out) == ZY_VAL_OK);
    CHECK(out.as.real == 0x1p63);
    CHECK(zy_meta_type_coerce(ZY_META_TYPE_REAL, zy_real(3.7), false, &out) == ZY_VAL_OK);
    CHECK(out.as.real == 3.7);
    CHECK(zy_meta_type_coerce(ZY_META_TYPE_DYNAMIC, zy_octet(2), false, &out) == ZY_VAL_OK);
    CHECK(out.tag == ZY_VALUE_OCTET && out.as.octet == 2);
    CHECK(zy_meta_type_coerce(ZY_META_TYPE_DYNAMIC, zy_nil(), false, &out) == ZY_VAL_OK);
    CHECK(out.tag == ZY_VALUE_NIL);

    out = zy_whole(99);
    CHECK(zy_meta_type_coerce(ZY_META_TYPE_WHOLE, zy_real(1.0), false, &out) == ZY_VAL_BAD_TYPE);
    CHECK(zy_meta_type_coerce(ZY_META_TYPE_WHOLE, zy_octet(1), false, &out) == ZY_VAL_BAD_TYPE);
    CHECK(zy_meta_type_coerce(ZY_META_TYPE_REAL, zy_octet(1), false, &out) == ZY_VAL_BAD_TYPE);
    CHECK(zy_meta_type_coerce(ZY_META_TYPE_REAL, zy_logic(true), false, &out) == ZY_VAL_BAD_TYPE);
    CHECK(zy_meta_type_coerce(ZY_META_TYPE_WHOLE, zy_nil(), false, &out) == ZY_VAL_BAD_TYPE);
    CHECK(zy_meta_type_coerce(ZY_META_TYPE_OCTET, zy_whole(1), false, &out) == ZY_VAL_BAD_TYPE);
    CHECK(zy_meta_type_coerce(ZY_META_TYPE_INVALID, zy_whole(1), false, &out) == ZY_VAL_BAD_TYPE);
    CHECK(zy_meta_type_coerce(ZY_META_TYPE_REAL, zy_whole(1), false, NULL) == ZY_VAL_BAD_TYPE);
    CHECK(out.tag == ZY_VALUE_WHOLE && out.as.whole == 99);
    return true;
}

static bool test_literal_conversion(void)
{
    ZyValue out = zy_nil();
    CHECK(zy_meta_type_coerce(ZY_META_TYPE_OCTET, zy_whole(0), true, &out) == ZY_VAL_OK);
    CHECK(out.tag == ZY_VALUE_OCTET && out.as.octet == 0);
    CHECK(zy_meta_type_coerce(ZY_META_TYPE_OCTET, zy_whole(255), true, &out) == ZY_VAL_OK);
    CHECK(out.tag == ZY_VALUE_OCTET && out.as.octet == 255);
    CHECK(zy_meta_type_coerce(ZY_META_TYPE_OCTET, zy_whole(256), true, &out) == ZY_VAL_OVERFLOW);
    CHECK(zy_meta_type_coerce(ZY_META_TYPE_OCTET, zy_whole(-1), true, &out) == ZY_VAL_OVERFLOW);
    CHECK(zy_meta_type_coerce(ZY_META_TYPE_OCTET, zy_real(5.0), true, &out) == ZY_VAL_BAD_TYPE);
    CHECK(out.tag == ZY_VALUE_OCTET && out.as.octet == 255);
    ZyError error;
    CHECK(zy_error_from_value_status(ZY_VAL_OVERFLOW, (ZyDiagnosticSpan){0}, &error) == ZY_ERROR_OVERFLOW);
    CHECK(zy_error_from_value_status(ZY_VAL_BAD_TYPE, (ZyDiagnosticSpan){0}, &error) == ZY_ERROR_TYPE);
    return true;
}

int main(int argc, char **argv)
{
    const struct { const char *name; bool (*run)(void); } cases[] = {
        {"type_bridge", test_type_bridge},
        {"implicit_conversion", test_implicit_conversion},
        {"literal_conversion", test_literal_conversion}
    };
    unsigned count = 0;
    for (size_t i = 0; i < sizeof(cases)/sizeof(cases[0]); ++i) {
        if (argc > 1 && strcmp(argv[1], cases[i].name) != 0) continue;
        if (!cases[i].run()) return 1;
        ++count;
    }
    return count ? 0 : 2;
}
