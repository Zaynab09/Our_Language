#include "zyron/class_factory.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #expr); \
        return false; \
    } \
} while (0)

/* Test double only. Production class layout belongs to Umed/Yahyo. */
struct ZyClass { int marker; };

static const ZySourceSpan position = {1, 20, 30, 3, 5, 3, 15};
static const ZySourceSpan other_position = {2, 1, 2, 1, 2, 1, 3};

static bool test_diagnostic(void)
{
    ZyError error = {0};
    char buffer[1024];
    CHECK(!zy_error_present(&error));
    CHECK(zy_diagnostic_format(&error, NULL, buffer, sizeof(buffer)) == -1);
    CHECK(zy_span_valid(position));
    CHECK(!zy_span_valid((ZySourceSpan){0}));
    CHECK(!zy_span_valid((ZySourceSpan){1, 5, 2, 1, 1, 1, 2}));
    char message[] = "invalid %s declaration";
    zy_error_set(&error, ZY_ERROR_CLASS, ZY_PHASE_SEMANTIC, position, message);
    message[0] = 'X';
    CHECK(zy_error_present(&error));
    CHECK(error.span.source_id == 1 && error.span.start_byte == 20 && error.span.end_byte == 30);
    CHECK(error.span.line == 3 && error.span.column == 5 && error.span.end_column == 15);
    int required = zy_diagnostic_format(&error, "main.zy", NULL, 0);
    CHECK(required > 0);
    CHECK(zy_diagnostic_format(&error, "main.zy", buffer, sizeof(buffer)) == required);
    CHECK(strcmp(buffer, "main.zy:3:5: semantic error [class]: invalid %s declaration") == 0);
    CHECK(zy_diagnostic_format_source(&error, "main.zy", "abcd invalid", buffer, sizeof(buffer)) > required);
    CHECK(strstr(buffer, "\nabcd invalid\n    ^") != NULL);
    CHECK(zy_diagnostic_format_source(&error, "main.zy", "a", buffer, sizeof(buffer)) == required);
    CHECK(zy_diagnostic_format_source(&error, "main.zy", "\xc3\xa9" "abc invalid", buffer, sizeof(buffer)) > required);
    CHECK(strstr(buffer, "\n    ^") != NULL);
    static const struct { ZyErrorCode code; const char *name; } faults[] = {
        {ZY_ERROR_LEXICAL, "LexicalError"}, {ZY_ERROR_SYNTAX, "SyntaxError"},
        {ZY_ERROR_SEMANTIC, "SemanticError"}, {ZY_ERROR_TYPE, "TypeError"},
        {ZY_ERROR_NAME, "NameError"}, {ZY_ERROR_ATTRIBUTE, "AttributeError"},
        {ZY_ERROR_INDEX, "IndexError"}, {ZY_ERROR_KEY, "KeyError"},
        {ZY_ERROR_VALUE, "ValueError"}, {ZY_ERROR_ZERO_DIVISION, "ZeroDivisionError"},
        {ZY_ERROR_MEMORY, "MemoryError"}, {ZY_ERROR_MODULE, "ImportError"},
        {ZY_ERROR_RUNTIME, "RuntimeError"}, {ZY_ERROR_STOP_ITERATION, "StopIteration"},
        {ZY_ERROR_METACLASS, "MetaclassError"}, {ZY_ERROR_CANCELLED, "CancelledError"}
    };
    for (size_t i = 0; i < sizeof(faults) / sizeof(faults[0]); ++i) {
        CHECK(strcmp(zy_error_fault_name(faults[i].code), faults[i].name) == 0);
        CHECK(strcmp(zy_error_code_name(faults[i].code), "unknown") != 0);
    }
    CHECK(zy_error_fault_name(ZY_ERROR_NONE) == NULL);
    CHECK(zy_error_fault_name(ZY_ERROR_INTERNAL) == NULL);
    char small[5];
    CHECK(zy_diagnostic_format(&error, "main.zy", small, sizeof(small)) == required);
    CHECK(small[4] == '\0');
    CHECK(zy_diagnostic_format(&error, NULL, NULL, 2) == -1);
    char long_message[ZY_ERROR_MESSAGE_CAPACITY + 10];
    memset(long_message, 'x', sizeof(long_message) - 1);
    long_message[sizeof(long_message) - 1] = '\0';
    /* Place a two-byte UTF-8 character across the truncation boundary. */
    long_message[ZY_ERROR_MESSAGE_CAPACITY - 2] = (char)0xc3;
    long_message[ZY_ERROR_MESSAGE_CAPACITY - 1] = (char)0xa9;
    zy_error_set(&error, ZY_ERROR_RUNTIME, ZY_PHASE_RUNTIME, position, long_message);
    CHECK(error.message_truncated);
    CHECK(strlen(error.message) == ZY_ERROR_MESSAGE_CAPACITY - 2);
    CHECK(zy_diagnostic_format(&error, "main.zy", buffer, sizeof(buffer)) > 0);
    CHECK(strstr(buffer, "[truncated]") != NULL);
    zy_error_set(&error, ZY_ERROR_NONE, ZY_PHASE_UNKNOWN, position, NULL);
    CHECK(!zy_error_present(&error));
    CHECK(error.message[0] == '\0');
    return true;
}

static ZyTypeMatch compatible(void *context, const ZyClass *expected, const ZyClass *actual)
{
    const ZyClass *parent = context;
    return expected == parent && actual->marker == 2 ? ZY_TYPE_YES : ZY_TYPE_NO;
}

static bool test_types(void)
{
    static const char *const expected_names[] = {
        "whole", "real", "logic", "text", "rune", "octet", "nil", "list", "tuple",
        "map", "set", "vector", "span", "callable", "instance", "iterator", "stream",
        "module", "fault", "task", "dynamic"
    };
    ZyTypeRef parsed;
    for (size_t i = 0; i < sizeof(expected_names) / sizeof(expected_names[0]); ++i) {
        CHECK(zy_type_from_name(expected_names[i], &parsed));
        CHECK(zy_type_valid(parsed));
        CHECK(strcmp(zy_type_name(parsed.kind), expected_names[i]) == 0);
        CHECK(zy_type_match(parsed, parsed, NULL, NULL) == ZY_TYPE_YES);
    }
    CHECK(!zy_type_from_name("int", &parsed));
    CHECK(parsed.kind == ZY_TYPE_INVALID);
    CHECK(!zy_type_from_name(NULL, &parsed));
    CHECK(!zy_type_from_name("whole", NULL));
    CHECK(zy_type_match((ZyTypeRef){ZY_TYPE_WHOLE, NULL}, (ZyTypeRef){ZY_TYPE_TEXT, NULL}, NULL, NULL) == ZY_TYPE_NO);
    CHECK(zy_type_match((ZyTypeRef){ZY_TYPE_DYNAMIC, NULL}, (ZyTypeRef){ZY_TYPE_NIL, NULL}, NULL, NULL) == ZY_TYPE_YES);
    CHECK(zy_type_match((ZyTypeRef){ZY_TYPE_WHOLE, NULL}, (ZyTypeRef){ZY_TYPE_DYNAMIC, NULL}, NULL, NULL) == ZY_TYPE_DEFERRED);
    CHECK(zy_type_match((ZyTypeRef){ZY_TYPE_REAL, NULL}, (ZyTypeRef){ZY_TYPE_WHOLE, NULL}, NULL, NULL) == ZY_TYPE_DEFERRED);
    ZyClass parent = {1}, child = {2}, unrelated = {3};
    ZyTypeRef base = {ZY_TYPE_INSTANCE, &parent}, sub = {ZY_TYPE_INSTANCE, &child};
    CHECK(zy_type_match(base, base, NULL, NULL) == ZY_TYPE_YES);
    CHECK(zy_type_match(base, sub, NULL, NULL) == ZY_TYPE_DEFERRED);
    CHECK(zy_type_match(base, sub, compatible, &parent) == ZY_TYPE_YES);
    CHECK(zy_type_match(base, (ZyTypeRef){ZY_TYPE_INSTANCE, &unrelated}, compatible, &parent) == ZY_TYPE_NO);
    CHECK(zy_type_match((ZyTypeRef){ZY_TYPE_INSTANCE, NULL}, sub, NULL, NULL) == ZY_TYPE_YES);
    CHECK(!zy_type_valid((ZyTypeRef){ZY_TYPE_WHOLE, &parent}));
    return true;
}

typedef struct Fixture {
    ZyClass object;
    unsigned before_count, create_count, after_count, discard_count;
    int stage;
    bool bad_order, reject, fail_create, fail_after, silent_failure;
} Fixture;

static bool before(void *context, const ZyClassDeclaration *decl, ZyError *error)
{
    Fixture *f = context;
    ++f->before_count;
    if (f->stage != 0 || strcmp(decl->name, "User") != 0) {
        f->bad_order = true;
    }
    f->stage = 1;
    if (f->reject) {
        zy_error_set(error, ZY_ERROR_METACLASS, ZY_PHASE_RUNTIME, other_position, "hook rejected User");
        return false;
    }
    return true;
}

static bool create(void *context, const ZyClassDeclaration *decl, ZyClass **out, ZyError *error)
{
    Fixture *f = context;
    ++f->create_count;
    if (decl->name == NULL || f->stage > 1) {
        f->bad_order = true;
    }
    f->stage = 2;
    *out = &f->object;
    if (f->fail_create) {
        if (!f->silent_failure) {
            zy_error_set(error, ZY_ERROR_MEMORY, ZY_PHASE_RUNTIME, (ZySourceSpan){0}, "allocation failed");
        }
        return false;
    }
    return true;
}

static bool after(void *context, const ZyClassDeclaration *decl, ZyClass *created, ZyError *error)
{
    Fixture *f = context;
    ++f->after_count;
    if (f->stage != 2 || created != &f->object || decl->name == NULL) {
        f->bad_order = true;
    }
    f->stage = 3;
    created->marker = 42;
    if (f->fail_after) {
        zy_error_set(error, ZY_ERROR_METACLASS, ZY_PHASE_RUNTIME, (ZySourceSpan){0}, "finalize failed");
        return false;
    }
    return true;
}

static void discard(void *context, ZyClass *created)
{
    Fixture *f = context;
    ++f->discard_count;
    if (created != &f->object) {
        f->bad_order = true;
    }
}

static bool test_factory(void)
{
    Fixture f = {0};
    ZyClassBackend backend = {&f, create, discard};
    ZyMetaclassHooks hooks = {&f, before, after};
    ZyClassDeclaration decl = {"User", NULL, 0, NULL, position};
    ZyClass *out = NULL;
    ZyError error = {0};
    CHECK(zy_class_factory_create(&backend, NULL, &decl, &out, &error));
    CHECK(out == &f.object && f.create_count == 1 && !zy_error_present(&error));
    CHECK(!f.bad_order && f.discard_count == 0);

    f = (Fixture){0};
    CHECK(zy_class_factory_create(&backend, &hooks, &decl, &out, &error));
    CHECK(out->marker == 42 && f.before_count == 1 && f.after_count == 1);
    CHECK(f.stage == 3 && !f.bad_order && f.discard_count == 0);

    f = (Fixture){0};
    decl.name = "";
    CHECK(!zy_class_factory_create(&backend, &hooks, &decl, &out, &error));
    CHECK(out == NULL && error.code == ZY_ERROR_CLASS && f.create_count == 0);
    CHECK(error.span.line == position.line && error.span.column == position.column);
    decl.name = "User";
    const ZyClass *bases[] = {NULL};
    decl.bases = bases;
    decl.base_count = 1;
    CHECK(!zy_class_factory_create(&backend, &hooks, &decl, &out, &error));
    CHECK(out == NULL && f.before_count == 0);
    ZyClass parent = {1}, second = {2};
    const ZyClass *multiple[] = {&parent, &second};
    decl.bases = multiple;
    decl.base_count = 2;
    CHECK(!zy_class_factory_create(&backend, &hooks, &decl, &out, &error));
    CHECK(out == NULL && error.code == ZY_ERROR_CLASS && f.before_count == 0);
    decl.bases = NULL;
    decl.base_count = 0;

    f = (Fixture){0};
    f.reject = true;
    CHECK(!zy_class_factory_create(&backend, &hooks, &decl, &out, &error));
    CHECK(out == NULL && error.code == ZY_ERROR_METACLASS && f.create_count == 0);
    CHECK(error.span.source_id == other_position.source_id);

    f = (Fixture){0};
    f.fail_create = true;
    CHECK(!zy_class_factory_create(&backend, &hooks, &decl, &out, &error));
    CHECK(out == NULL && error.code == ZY_ERROR_MEMORY && f.discard_count == 1);
    CHECK(error.span.start_byte == position.start_byte && f.after_count == 0 && !f.bad_order);

    f = (Fixture){0};
    f.fail_create = true;
    f.silent_failure = true;
    CHECK(!zy_class_factory_create(&backend, &hooks, &decl, &out, &error));
    CHECK(error.code == ZY_ERROR_CLASS && f.discard_count == 1);

    f = (Fixture){0};
    f.fail_after = true;
    CHECK(!zy_class_factory_create(&backend, &hooks, &decl, &out, &error));
    CHECK(out == NULL && error.code == ZY_ERROR_METACLASS && f.discard_count == 1);
    CHECK(error.span.end_byte == position.end_byte && !f.bad_order);

    f = (Fixture){0};
    CHECK(zy_class_factory_create(&backend, NULL, &decl, &out, NULL));
    CHECK(out == &f.object);
    CHECK(!zy_class_factory_create(NULL, NULL, &decl, &out, &error));
    CHECK(out == NULL && error.code == ZY_ERROR_INTERNAL);
    return true;
}

int main(void)
{
    if (!test_diagnostic() || !test_types() || !test_factory()) {
        return 1;
    }
    puts("ZYRON metaclasses: all tests passed");
    return 0;
}
