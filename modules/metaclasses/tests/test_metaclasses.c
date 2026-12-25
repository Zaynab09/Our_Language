#include "zyron/class_factory.h"
#include "zyron/value_diagnostic.h"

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

static const ZyDiagnosticSpan position = {1, 20, 30, 3, 5, 3, 15};
static const ZyDiagnosticSpan other_position = {2, 1, 2, 1, 2, 1, 3};

static bool test_diagnostic(void)
{
    ZyError error = {0};
    char buffer[1024];
    CHECK(!zy_error_present(&error));
    CHECK(zy_diagnostic_format(&error, NULL, buffer, sizeof(buffer)) == -1);
    CHECK(zy_span_valid(position));
    CHECK(!zy_span_valid((ZyDiagnosticSpan){0}));
    CHECK(!zy_span_valid((ZyDiagnosticSpan){1, 5, 2, 1, 1, 1, 2}));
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
        {ZY_ERROR_METACLASS, "MetaclassError"}, {ZY_ERROR_CANCELLED, "CancelledError"},
        {ZY_ERROR_OVERFLOW, "OverflowError"}, {ZY_ERROR_RECURSION, "RecursionError"}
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

static bool test_diagnostic_boundaries(void)
{
    ZyError error = {0};
    char full[1024], partial[1024];
    CHECK(!zy_error_present(NULL));
    zy_error_clear(NULL);
    zy_error_set(NULL, ZY_ERROR_KEY, ZY_PHASE_RUNTIME, position, "missing key");
    CHECK(!zy_span_valid((ZyDiagnosticSpan){1, 0, 1, 2, 1, 1, 1}));
    CHECK(!zy_span_valid((ZyDiagnosticSpan){1, 0, 1, 1, 2, 1, 1}));
    CHECK(zy_span_valid((ZyDiagnosticSpan){1, 10, 10, 1, 4, 1, 4}));
    zy_error_set(&error, ZY_ERROR_KEY, ZY_PHASE_RUNTIME, position, "missing key");
    int plain = zy_diagnostic_format(&error, "main.zy", NULL, 0);
    int total = zy_diagnostic_format_source(&error, "main.zy", "abcd map", full, sizeof(full));
    CHECK(plain > 0 && total > plain && (size_t)total == strlen(full));
    CHECK(zy_diagnostic_format_source(&error, "main.zy", "abcd map", NULL, 0) == total);
    /* Verify snprintf-style return, termination, prefix and canaries for every capacity. */
    for (size_t cap = 0; cap <= (size_t)total + 1; ++cap) {
        memset(partial, 'X', sizeof(partial));
        CHECK(zy_diagnostic_format_source(&error, "main.zy", "abcd map", partial, cap) == total);
        if (cap != 0) {
            size_t used = cap - 1 < (size_t)total ? cap - 1 : (size_t)total;
            CHECK(memcmp(partial, full, used) == 0);
            CHECK(partial[used] == '\0');
        }
        CHECK(partial[cap] == 'X');
    }
    CHECK(zy_diagnostic_format_source(&error, "main.zy", "abcd\tmap", partial, sizeof(partial)) == plain);
    CHECK(zy_diagnostic_format_source(&error, "main.zy", "abcd\nmap", partial, sizeof(partial)) == plain);
    CHECK(zy_diagnostic_format_source(&error, "main.zy", NULL, partial, sizeof(partial)) == plain);
    CHECK(zy_diagnostic_format_source(&error, "main.zy", "abcd", partial, sizeof(partial)) > plain);
    CHECK(strstr(partial, "\nabcd\n    ^") != NULL);
    CHECK(zy_diagnostic_format_source(&error, "main.zy", "abcd", NULL, 1) == -1);
    zy_error_set(&error, ZY_ERROR_CANCELLED, ZY_PHASE_RUNTIME, (ZyDiagnosticSpan){0}, NULL);
    CHECK(zy_diagnostic_format_source(&error, NULL, "ignored", partial, sizeof(partial)) > 0);
    CHECK(strcmp(partial, "runtime error [cancelled]: ") == 0);
    CHECK(zy_error_fault_name((ZyErrorCode)999) == NULL);
    CHECK(strcmp(zy_error_code_name((ZyErrorCode)999), "unknown") == 0);
    CHECK(strcmp(zy_error_phase_name((ZyErrorPhase)999), "unknown") == 0);
    zy_error_clear(&error);
    CHECK(zy_diagnostic_format_source(&error, NULL, NULL, partial, sizeof(partial)) == -1);
    CHECK(partial[0] == '\0');
    return true;
}

static ZyTypeMatch compatible(void *context, const ZyClass *expected, const ZyClass *actual)
{
    const ZyClass *parent = context;
    return expected == parent && actual->marker == 2 ? ZY_META_TYPE_YES : ZY_META_TYPE_NO;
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
        CHECK(zy_meta_type_from_name(expected_names[i], &parsed));
        CHECK(zy_meta_type_valid(parsed));
        CHECK(strcmp(zy_meta_type_name(parsed.kind), expected_names[i]) == 0);
        CHECK(zy_meta_type_match(parsed, parsed, NULL, NULL) == ZY_META_TYPE_YES);
    }
    CHECK(!zy_meta_type_from_name("int", &parsed));
    CHECK(parsed.kind == ZY_META_TYPE_INVALID);
    CHECK(!zy_meta_type_from_name(NULL, &parsed));
    CHECK(!zy_meta_type_from_name("whole", NULL));
    CHECK(zy_meta_type_match((ZyTypeRef){ZY_META_TYPE_WHOLE, NULL}, (ZyTypeRef){ZY_META_TYPE_TEXT, NULL}, NULL, NULL) == ZY_META_TYPE_NO);
    CHECK(zy_meta_type_match((ZyTypeRef){ZY_META_TYPE_DYNAMIC, NULL}, (ZyTypeRef){ZY_META_TYPE_NIL, NULL}, NULL, NULL) == ZY_META_TYPE_YES);
    CHECK(zy_meta_type_match((ZyTypeRef){ZY_META_TYPE_WHOLE, NULL}, (ZyTypeRef){ZY_META_TYPE_DYNAMIC, NULL}, NULL, NULL) == ZY_META_TYPE_DEFERRED);
    CHECK(zy_meta_type_match((ZyTypeRef){ZY_META_TYPE_REAL, NULL}, (ZyTypeRef){ZY_META_TYPE_WHOLE, NULL}, NULL, NULL) == ZY_META_TYPE_DEFERRED);
    ZyClass parent = {1}, child = {2}, unrelated = {3};
    ZyTypeRef base = {ZY_META_TYPE_INSTANCE, &parent}, sub = {ZY_META_TYPE_INSTANCE, &child};
    CHECK(zy_meta_type_match(base, base, NULL, NULL) == ZY_META_TYPE_YES);
    CHECK(zy_meta_type_match(base, sub, NULL, NULL) == ZY_META_TYPE_DEFERRED);
    CHECK(zy_meta_type_match(base, sub, compatible, &parent) == ZY_META_TYPE_YES);
    CHECK(zy_meta_type_match(base, (ZyTypeRef){ZY_META_TYPE_INSTANCE, &unrelated}, compatible, &parent) == ZY_META_TYPE_NO);
    CHECK(zy_meta_type_match((ZyTypeRef){ZY_META_TYPE_INSTANCE, NULL}, sub, NULL, NULL) == ZY_META_TYPE_YES);
    CHECK(!zy_meta_type_valid((ZyTypeRef){ZY_META_TYPE_WHOLE, &parent}));
    return true;
}

static ZyTypeMatch invalid_compatibility(void *context, const ZyClass *expected,
                                         const ZyClass *actual)
{
    (void)context;
    (void)expected;
    (void)actual;
    return (ZyTypeMatch)99;
}

static bool test_type_boundaries(void)
{
    ZyClass parent = {1}, child = {2};
    ZyTypeRef invalid = {ZY_META_TYPE_INVALID, NULL};
    ZyTypeRef dynamic = {ZY_META_TYPE_DYNAMIC, NULL};
    ZyTypeRef base = {ZY_META_TYPE_INSTANCE, &parent};
    ZyTypeRef sub = {ZY_META_TYPE_INSTANCE, &child};
    ZyTypeRef unspecified_instance = {ZY_META_TYPE_INSTANCE, NULL};
    CHECK(zy_meta_type_name(ZY_META_TYPE_INVALID) == NULL);
    CHECK(zy_meta_type_name((ZyTypeKind)999) == NULL);
    CHECK(!zy_meta_type_valid((ZyTypeRef){(ZyTypeKind)999, NULL}));
    CHECK(zy_meta_type_match(dynamic, invalid, NULL, NULL) == ZY_META_TYPE_NO);
    CHECK(zy_meta_type_match(invalid, dynamic, NULL, NULL) == ZY_META_TYPE_NO);
    CHECK(zy_meta_type_match(base, unspecified_instance, NULL, NULL) == ZY_META_TYPE_DEFERRED);
    CHECK(zy_meta_type_match(base, sub, invalid_compatibility, NULL) == ZY_META_TYPE_DEFERRED);
    CHECK(zy_meta_type_match((ZyTypeRef){ZY_META_TYPE_LOGIC, NULL},
                        (ZyTypeRef){ZY_META_TYPE_WHOLE, NULL}, NULL, NULL) == ZY_META_TYPE_NO);
    CHECK(zy_meta_type_match((ZyTypeRef){ZY_META_TYPE_LIST, NULL},
                        (ZyTypeRef){ZY_META_TYPE_MAP, NULL}, NULL, NULL) == ZY_META_TYPE_NO);
    CHECK(zy_meta_type_match((ZyTypeRef){ZY_META_TYPE_ITERATOR, NULL},
                        (ZyTypeRef){ZY_META_TYPE_LIST, NULL}, NULL, NULL) == ZY_META_TYPE_NO);
    CHECK(zy_meta_type_match((ZyTypeRef){ZY_META_TYPE_WHOLE, NULL},
                          (ZyTypeRef){ZY_META_TYPE_REAL, NULL}, NULL, NULL) == ZY_META_TYPE_NO);
    CHECK(zy_meta_type_match((ZyTypeRef){ZY_META_TYPE_OCTET, NULL},
                          (ZyTypeRef){ZY_META_TYPE_WHOLE, NULL}, NULL, NULL) == ZY_META_TYPE_NO);
    CHECK(zy_meta_type_match((ZyTypeRef){ZY_META_TYPE_REAL, NULL},
                          (ZyTypeRef){ZY_META_TYPE_OCTET, NULL}, NULL, NULL) == ZY_META_TYPE_NO);
    for (int k = ZY_META_TYPE_WHOLE; k <= ZY_META_TYPE_DYNAMIC; ++k) {
        ZyTypeRef kind = {(ZyTypeKind)k, NULL};
        CHECK(zy_meta_type_match(dynamic, kind, NULL, NULL) == ZY_META_TYPE_YES);
        CHECK(zy_meta_type_match(kind, dynamic, NULL, NULL) ==
              (k == ZY_META_TYPE_DYNAMIC ? ZY_META_TYPE_YES : ZY_META_TYPE_DEFERRED));
    }
    return true;
}

typedef struct Fixture {
    ZyClass object;
    unsigned before_count, create_count, after_count, discard_count;
    int stage;
    bool bad_order, reject, fail_create, fail_after, silent_failure;
    bool null_result, create_reports_error, before_reports_error, after_reports_error;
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
    if (f->before_reports_error) {
        zy_error_set(error, ZY_ERROR_KEY, ZY_PHASE_RUNTIME, other_position, "hook error");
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
    *out = f->null_result ? NULL : &f->object;
    if (f->create_reports_error) {
        zy_error_set(error, ZY_ERROR_MEMORY, ZY_PHASE_RUNTIME, other_position, "backend error");
    }
    if (f->fail_create) {
        if (!f->silent_failure) {
            zy_error_set(error, ZY_ERROR_MEMORY, ZY_PHASE_RUNTIME, (ZyDiagnosticSpan){0}, "allocation failed");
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
        zy_error_set(error, ZY_ERROR_METACLASS, ZY_PHASE_RUNTIME, (ZyDiagnosticSpan){0}, "finalize failed");
        return false;
    }
    if (f->after_reports_error) {
        zy_error_set(error, ZY_ERROR_CANCELLED, ZY_PHASE_RUNTIME, other_position, "hook cancelled");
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

static bool test_factory_boundaries(void)
{
    Fixture f = {0};
    ZyClassBackend backend = {&f, create, discard};
    ZyMetaclassHooks hooks = {&f, before, after};
    ZyClass parent = {1};
    const ZyClass *bases[] = {&parent};
    ZyClassDeclaration decl = {"User", bases, 1, NULL, position};
    ZyClass *out = NULL;
    ZyError error = {0};

    /* A single non-null base is valid, and a stale error must be cleared. */
    zy_error_set(&error, ZY_ERROR_RUNTIME, ZY_PHASE_RUNTIME, position, "old error");
    CHECK(zy_class_factory_create(&backend, &hooks, &decl, &out, &error));
    CHECK(out == &f.object && !zy_error_present(&error) && !f.bad_order);

    f = (Fixture){0};
    ZyMetaclassHooks before_only = {&f, before, NULL};
    CHECK(zy_class_factory_create(&backend, &before_only, &decl, &out, &error));
    CHECK(f.before_count == 1 && f.after_count == 0 && f.create_count == 1);
    f = (Fixture){0};
    ZyMetaclassHooks after_only = {&f, NULL, after};
    CHECK(zy_class_factory_create(&backend, &after_only, &decl, &out, &error));
    CHECK(f.before_count == 0 && f.after_count == 1 && f.create_count == 1 && !f.bad_order);

    f = (Fixture){0};
    CHECK(!zy_class_factory_create(&backend, &hooks, NULL, &out, &error));
    CHECK(out == NULL && error.code == ZY_ERROR_CLASS && f.create_count == 0);
    CHECK(!zy_class_factory_create(&backend, &hooks, &decl, NULL, &error));
    CHECK(error.code == ZY_ERROR_INTERNAL && f.create_count == 0);
    ZyClassBackend incomplete = {&f, create, NULL};
    CHECK(!zy_class_factory_create(&incomplete, &hooks, &decl, &out, &error));
    CHECK(out == NULL && error.code == ZY_ERROR_INTERNAL && f.create_count == 0);

    f = (Fixture){0};
    f.null_result = true;
    CHECK(!zy_class_factory_create(&backend, &hooks, &decl, &out, &error));
    CHECK(out == NULL && error.code == ZY_ERROR_CLASS && f.discard_count == 0 && f.after_count == 0);

    f = (Fixture){0};
    f.before_reports_error = true;
    CHECK(!zy_class_factory_create(&backend, &hooks, &decl, &out, &error));
    CHECK(out == NULL && error.code == ZY_ERROR_KEY && f.create_count == 0);

    f = (Fixture){0};
    f.create_reports_error = true;
    CHECK(!zy_class_factory_create(&backend, &hooks, &decl, &out, &error));
    CHECK(out == NULL && error.code == ZY_ERROR_MEMORY && f.discard_count == 1 && f.after_count == 0);

    f = (Fixture){0};
    f.after_reports_error = true;
    CHECK(!zy_class_factory_create(&backend, &hooks, &decl, &out, &error));
    CHECK(out == NULL && error.code == ZY_ERROR_CANCELLED && f.discard_count == 1);
    CHECK(error.span.source_id == other_position.source_id && !f.bad_order);

    f = (Fixture){0};
    f.fail_after = true;
    CHECK(!zy_class_factory_create(&backend, &hooks, &decl, &out, NULL));
    CHECK(out == NULL && f.discard_count == 1);
    return true;
}

static bool test_value_status(void)
{
    static const struct {
        ZyValueStatus status;
        ZyErrorCode code;
        const char *fault;
    } cases[] = {
        {ZY_VAL_OVERFLOW, ZY_ERROR_OVERFLOW, "OverflowError"},
        {ZY_VAL_ZERO_DIVIDE, ZY_ERROR_ZERO_DIVISION, "ZeroDivisionError"},
        {ZY_VAL_BAD_SHIFT, ZY_ERROR_VALUE, "ValueError"},
        {ZY_VAL_BAD_VALUE, ZY_ERROR_VALUE, "ValueError"},
        {ZY_VAL_BAD_TEXT, ZY_ERROR_VALUE, "ValueError"},
        {ZY_VAL_BAD_TYPE, ZY_ERROR_TYPE, "TypeError"},
        {ZY_VAL_UNHASHABLE, ZY_ERROR_TYPE, "TypeError"},
        {ZY_VAL_TOO_DEEP, ZY_ERROR_RECURSION, "RecursionError"},
        {ZY_VAL_OOM, ZY_ERROR_MEMORY, "MemoryError"},
        {ZY_VAL_UNSUPPORTED, ZY_ERROR_INTERNAL, NULL},
        {(ZyValueStatus)999, ZY_ERROR_INTERNAL, NULL}
    };
    ZyError error = {0};
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        CHECK(zy_error_from_value_status(cases[i].status, position, &error) == cases[i].code);
        CHECK(zy_error_present(&error) && error.code == cases[i].code);
        CHECK(error.phase == ZY_PHASE_RUNTIME && error.message[0] != '\0');
        CHECK(error.span.source_id == position.source_id &&
              error.span.start_byte == position.start_byte &&
              error.span.end_byte == position.end_byte &&
              error.span.line == position.line &&
              error.span.column == position.column &&
              error.span.end_line == position.end_line &&
              error.span.end_column == position.end_column);
        const char *fault = zy_error_fault_name(error.code);
        if (cases[i].fault != NULL) {
            CHECK(fault != NULL && strcmp(fault, cases[i].fault) == 0);
        } else {
            CHECK(fault == NULL);
        }
        CHECK(zy_error_from_value_status(cases[i].status, position, NULL) == cases[i].code);
        CHECK(zy_error_from_value_status(ZY_VAL_OK, position, &error) == ZY_ERROR_NONE);
        CHECK(!zy_error_present(&error) && error.message[0] == '\0');
    }
    CHECK(zy_error_from_value_status(ZY_VAL_OK, position, NULL) == ZY_ERROR_NONE);
    return true;
}

int main(int argc, char **argv)
{
    static const struct {
        const char *name;
        bool (*run)(void);
    } cases[] = {
        {"diagnostic", test_diagnostic},
        {"diagnostic_boundaries", test_diagnostic_boundaries},
        {"types", test_types},
        {"type_boundaries", test_type_boundaries},
        {"factory", test_factory},
        {"factory_boundaries", test_factory_boundaries},
        {"value_status", test_value_status}
    };
    unsigned count = 0;
    bool all_passed = true;
    if (argc > 2) {
        fprintf(stderr, "Usage: %s [test-name]\n", argv[0]);
        return 2;
    }
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        if (argc == 2 && strcmp(argv[1], cases[i].name) != 0) {
            continue;
        }
        ++count;
        bool passed = cases[i].run();
        printf("%s: %s\n", cases[i].name, passed ? "PASS" : "FAIL");
        all_passed = all_passed && passed;
    }
    if (count == 0) {
        fprintf(stderr, "Unknown test: %s\n", argv[1]);
        return 2;
    }
    return all_passed ? 0 : 1;
}
