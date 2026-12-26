#include "zyron/fault.h"
#include "mock_runtime.h"

#include <stdio.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); return false; } } while (0)

static bool test_fault_create(ZyHeap *heap)
{
    ZyDiagnosticSpan span = {.source_id=9, .start_byte=12, .end_byte=17, .line=2, .column=3, .end_line=2, .end_column=8};
    ZyError error;
    ZyValue out = zy_whole(99);
    zy_error_set(&error, ZY_ERROR_KEY, ZY_PHASE_RUNTIME, span, "missing key");
    CHECK(zy_fault_new(heap, &error, &out) == ZY_FAULT_OK);
    const ZyFault *fault = zy_fault_view(out);
    CHECK(fault != NULL && fault->header.kind == ZY_OBJ_FAULT);
    CHECK(fault->diagnostic.code == ZY_ERROR_KEY);
    CHECK(fault->diagnostic.span.source_id == 9 && fault->diagnostic.span.start_byte == 12);
    CHECK(fault->message_length == 11 && strcmp(fault->message, "missing key") == 0);
    zy_error_clear(&error);
    CHECK(strcmp(fault->diagnostic.message, "missing key") == 0);
    CHECK(zy_fault_new(heap, &error, &out) == ZY_FAULT_NO_ERROR);
    CHECK(zy_fault_view(out) == fault);
    zy_error_set(&error, ZY_ERROR_INTERNAL, ZY_PHASE_RUNTIME, span, "internal");
    CHECK(zy_fault_new(heap, &error, &out) == ZY_FAULT_NOT_PUBLIC);
    CHECK(zy_fault_view(out) == fault);
    CHECK(zy_fault_new(NULL, &error, &out) == ZY_FAULT_BAD_ARGUMENT);
    CHECK(zy_fault_new(heap, NULL, &out) == ZY_FAULT_BAD_ARGUMENT);
    CHECK(zy_fault_new(heap, &error, NULL) == ZY_FAULT_BAD_ARGUMENT);
    CHECK(zy_fault_view(zy_nil()) == NULL);
    CHECK(zy_fault_view(zy_from_object(NULL)) == NULL);
    CHECK(heap->allocations == 1 && !heap->nonleaf);
    zy_error_set(&error, ZY_ERROR_CANCELLED, ZY_PHASE_RUNTIME, span, "cancelled");
    heap->fail = true;
    CHECK(zy_fault_new(heap, &error, &out) == ZY_FAULT_OOM);
    CHECK(zy_fault_view(out) == fault && heap->allocations == 1);
    return true;
}

static bool test_fault_trigger(ZyHeap *heap)
{
    ZyDiagnosticSpan span = {.source_id=5, .start_byte=4, .end_byte=8};
    const char bytes[] = {'a', '\0', 'b'};
    ZyValue text = mock_text(heap, bytes, sizeof(bytes)), out = zy_nil();
    CHECK(zy_fault_view(text) == NULL);
    CHECK(zy_fault_from_trigger(heap, text, span, &out) == ZY_FAULT_OK);
    const ZyFault *fault = zy_fault_view(out);
    CHECK(fault != NULL && fault->diagnostic.code == ZY_ERROR_RUNTIME);
    CHECK(fault->diagnostic.span.source_id == 5);
    CHECK(fault->message_length == sizeof(bytes));
    CHECK(memcmp(fault->message, bytes, sizeof(bytes)) == 0);
    CHECK(fault->message[sizeof(bytes)] == '\0');
    CHECK(strcmp(fault->diagnostic.message, "a\\0b") == 0);
    CHECK(!fault->diagnostic.message_truncated);
    size_t count = heap->allocations;
    ZyValue same = zy_nil();
    heap->fail = true;
    CHECK(zy_fault_from_trigger(heap, out, (ZyDiagnosticSpan){0}, &same) == ZY_FAULT_OK);
    CHECK(same.as.object == out.as.object && heap->allocations == count);
    CHECK(zy_fault_from_trigger(heap, text, span, &same) == ZY_FAULT_OOM);
    CHECK(same.as.object == out.as.object);
    CHECK(zy_fault_from_trigger(heap, zy_whole(2), span, &same) == ZY_FAULT_BAD_OPERAND);
    CHECK(same.as.object == out.as.object);
    heap->fail = false;
    char long_text[ZY_ERROR_MESSAGE_CAPACITY + 8];
    memset(long_text, 'x', sizeof(long_text));
    /* A two-byte UTF-8 code point cannot fit in the last preview byte. */
    long_text[ZY_ERROR_MESSAGE_CAPACITY - 2] = (char)0xc3;
    long_text[ZY_ERROR_MESSAGE_CAPACITY - 1] = (char)0xa9;
    text = mock_text(heap, long_text, sizeof(long_text));
    CHECK(zy_fault_from_trigger(heap, text, span, &out) == ZY_FAULT_OK);
    fault = zy_fault_view(out);
    CHECK(fault != NULL && fault->message_length == sizeof(long_text));
    CHECK(memcmp(fault->message, long_text, sizeof(long_text)) == 0);
    CHECK(fault->diagnostic.message_truncated);
    CHECK(strlen(fault->diagnostic.message) == ZY_ERROR_MESSAGE_CAPACITY - 2);
    CHECK(!heap->nonleaf);
    return true;
}

static bool test_fault_value(ZyHeap *heap)
{
    const struct { ZyValueStatus status; ZyErrorCode code; } cases[] = {
        {ZY_VAL_OOM, ZY_ERROR_MEMORY}, {ZY_VAL_BAD_TYPE, ZY_ERROR_TYPE},
        {ZY_VAL_OVERFLOW, ZY_ERROR_OVERFLOW}, {ZY_VAL_ZERO_DIVIDE, ZY_ERROR_ZERO_DIVISION},
        {ZY_VAL_BAD_SHIFT, ZY_ERROR_VALUE}, {ZY_VAL_UNHASHABLE, ZY_ERROR_TYPE},
        {ZY_VAL_BAD_TEXT, ZY_ERROR_VALUE}, {ZY_VAL_BAD_VALUE, ZY_ERROR_VALUE},
        {ZY_VAL_TOO_DEEP, ZY_ERROR_RECURSION}
    };
    ZyDiagnosticSpan span = {.source_id=3};
    ZyError diagnostic;
    ZyValue out = zy_whole(99);
    CHECK(zy_fault_from_value_status(heap, ZY_VAL_OK, span, &out, &diagnostic) == ZY_FAULT_NO_ERROR);
    CHECK(out.tag == ZY_VALUE_WHOLE && out.as.whole == 99 && diagnostic.code == ZY_ERROR_NONE);
    CHECK(zy_fault_from_value_status(heap, ZY_VAL_UNSUPPORTED, span, &out, &diagnostic) == ZY_FAULT_NOT_PUBLIC);
    CHECK(diagnostic.code == ZY_ERROR_INTERNAL && out.as.whole == 99);
    CHECK(zy_fault_from_value_status(heap, (ZyValueStatus)999, span, &out, NULL) == ZY_FAULT_NOT_PUBLIC);
    for (size_t i = 0; i < sizeof(cases)/sizeof(cases[0]); ++i) {
        CHECK(zy_fault_from_value_status(heap, cases[i].status, span, &out, &diagnostic) == ZY_FAULT_OK);
        const ZyFault *fault = zy_fault_view(out);
        CHECK(fault != NULL && fault->diagnostic.code == cases[i].code);
        CHECK(fault->diagnostic.span.source_id == 3 && diagnostic.code == cases[i].code);
    }
    heap->fail = true;
    out = zy_whole(99);
    CHECK(zy_fault_from_value_status(heap, ZY_VAL_ZERO_DIVIDE, span, &out, &diagnostic) == ZY_FAULT_OOM);
    CHECK(out.as.whole == 99 && diagnostic.code == ZY_ERROR_ZERO_DIVISION);
    CHECK(heap->allocations == sizeof(cases)/sizeof(cases[0]) && !heap->nonleaf);
    return true;
}

int main(int argc, char **argv)
{
    const struct { const char *name; bool (*run)(ZyHeap *); } cases[] = {
        {"fault_create", test_fault_create},
        {"fault_trigger", test_fault_trigger},
        {"fault_value", test_fault_value}
    };
    unsigned count = 0;
    for (size_t i = 0; i < sizeof(cases)/sizeof(cases[0]); ++i) {
        if (argc > 1 && strcmp(argv[1], cases[i].name) != 0) continue;
        ZyHeap heap = {0};
        bool passed = cases[i].run(&heap);
        mock_heap_destroy(&heap);
        if (!passed) return 1;
        ++count;
    }
    return count == 0 ? 2 : 0;
}
