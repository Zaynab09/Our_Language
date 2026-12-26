/* Real Value, GC and Behruz frame integration. No fixtures or VM emulation. */
#include "zyron/fault.h"
#include "zyron/frame.h"
#include "zyron/operations.h"
#include "zyron/text.h"
#include "memory/gc.h"
#ifdef ZYRON_REAL_CLASS_FAULT_TEST
#include "zyron/umed_adapter.h"
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); return false; } } while (0)

static bool value_faults(ZyHeap *heap)
{
    const struct { ZyBinary op; ZyValue a, b; ZyErrorCode code; } cases[] = {
        {ZY_BINARY_DIV, zy_whole(1), zy_whole(0), ZY_ERROR_ZERO_DIVISION},
        {ZY_BINARY_ADD, zy_whole(INT64_MAX), zy_whole(1), ZY_ERROR_OVERFLOW},
        {ZY_BINARY_SHL, zy_whole(1), zy_whole(64), ZY_ERROR_VALUE},
        {ZY_BINARY_SUB, zy_nil(), zy_whole(1), ZY_ERROR_TYPE}
    };
    for (size_t i = 0; i < sizeof(cases)/sizeof(cases[0]); ++i) {
        ZyValue value = zy_whole(99), fault = zy_nil();
        ZyError diagnostic;
        ZyValueStatus status = zy_value_binary(heap, cases[i].op, cases[i].a, cases[i].b, &value);
        CHECK(status != ZY_VAL_OK && value.tag == ZY_VALUE_WHOLE && value.as.whole == 99);
        CHECK(zy_fault_from_value_status(heap, status, (ZyDiagnosticSpan){.source_id=7}, &fault, &diagnostic) == ZY_FAULT_OK);
        CHECK(diagnostic.code == cases[i].code && diagnostic.span.source_id == 7);
        CHECK(zy_fault_view(fault)->diagnostic.code == cases[i].code);
        CHECK(zy_gc_retain(heap, fault.as.object) && zy_gc_collect(heap, NULL));
        CHECK(zy_fault_view(fault)->diagnostic.span.source_id == 7);
        CHECK(zy_gc_release(heap, fault.as.object));
    }
    CHECK(zy_gc_collect(heap, NULL) && zy_heap_count(heap) == 0);
    return true;
}

static bool trigger_and_unwind(ZyHeap *heap)
{
    const char bytes[] = {'a', '\0', (char)0xc3, (char)0xa9};
    ZyValue text, fault, same;
    CHECK(zy_text_new(heap, bytes, sizeof(bytes), &text) == ZY_VAL_OK);
    CHECK(zy_fault_from_trigger(heap, text, (ZyDiagnosticSpan){.source_id=3}, &fault) == ZY_FAULT_OK);
    CHECK(zy_gc_retain(heap, fault.as.object));
    CHECK(zy_gc_collect(heap, NULL) && zy_heap_count(heap) == 1);
    CHECK(zy_fault_view(fault)->message_length == sizeof(bytes));
    CHECK(memcmp(zy_fault_view(fault)->message, bytes, sizeof(bytes)) == 0);

    const ZyHandler handlers[] = {{2, 8, 10, 1}, {0, 20, 30, 0}};
    const ZyFunction outer = {.name="outer", .local_count=2, .handlers=handlers, .handler_count=2};
    const ZyFunction inner = {.name="inner", .local_count=1};
    ZyCallStack calls = {0};
    size_t top = 1;
    CHECK(zy_call_enter(&calls, &outer, 0, &top) == ZY_CALL_OK);
    zy_call_current(&calls)->ip = 5;
    ++top; /* callee slot */
    CHECK(zy_call_enter(&calls, &inner, 0, &top) == ZY_CALL_OK);
    zy_call_current(&calls)->ip = 1;
    const size_t original_top = top;
    CHECK(!zy_call_unwind(&calls, 1, &top)); /* coroutine boundary */
    CHECK(calls.count == 2 && top == original_top);
    CHECK(zy_call_unwind(&calls, 0, &top));
    CHECK(calls.count == 1 && top == 4 && zy_call_current(&calls)->ip == 10);
    /* A traced VM-visible slot must receive the same object before release. */
    ZyGcObject *slot = fault.as.object;
    CHECK(zy_gc_add_root(heap, &slot) && zy_gc_release(heap, fault.as.object));
    CHECK(zy_gc_collect(heap, NULL));
    CHECK(zy_fault_from_trigger(heap, zy_from_object(slot), (ZyDiagnosticSpan){0}, &same) == ZY_FAULT_OK);
    CHECK(zy_value_identical(fault, same));
    CHECK(zy_fault_view(same)->diagnostic.span.source_id == 3);
    /* Rethrowing from outside the inner protected range selects the outer handler. */
    CHECK(zy_call_unwind(&calls, 0, &top));
    CHECK(top == 3 && zy_call_current(&calls)->ip == 30);
    CHECK(!zy_call_unwind(&calls, 0, &top) && calls.count == 1 && top == 3);
    CHECK(zy_gc_remove_root(heap, &slot));
    CHECK(zy_gc_collect(heap, NULL) && zy_heap_count(heap) == 0);
    return true;
}

static void *allocate(void *context, size_t bytes)
{
    return *(bool *)context ? NULL : malloc(bytes);
}

static void release(void *context, void *ptr)
{
    (void)context;
    free(ptr);
}

static bool allocation_failure(void)
{
    bool fail = false;
    ZyHeap *heap = zy_heap_create((ZyAllocator){&fail, allocate, release});
    CHECK(heap != NULL);
    fail = true;
    ZyValue result = zy_whole(99);
    ZyError diagnostic;
    CHECK(zy_fault_from_value_status(heap, ZY_VAL_ZERO_DIVIDE, (ZyDiagnosticSpan){.source_id=4}, &result, &diagnostic) == ZY_FAULT_OOM);
    CHECK(result.tag == ZY_VALUE_WHOLE && result.as.whole == 99);
    CHECK(diagnostic.code == ZY_ERROR_ZERO_DIVISION && diagnostic.span.source_id == 4);
    CHECK(zy_heap_count(heap) == 0);
    fail = false;
    zy_heap_destroy(heap);
    return true;
}

#ifdef ZYRON_REAL_CLASS_FAULT_TEST
typedef struct {
    ZyHeap *heap;
    ZyGcObject *pending;
} HookFaultContext;

static bool reject_after(void *context, const ZyClassDeclaration *decl,
                         ZyClass *created, ZyError *error)
{
    HookFaultContext *ctx = context;
    ZyValue fault;
    CHECK(zy_class_metaclass(created) != NULL);
    zy_error_set(error, ZY_ERROR_VALUE, ZY_PHASE_RUNTIME, decl->span, "hook rejected class");
    CHECK(zy_fault_new(ctx->heap, error, &fault) == ZY_FAULT_OK);
    ctx->pending = fault.as.object; /* traced VM pending-exception slot */
    CHECK(zy_gc_collect(ctx->heap, NULL));
    return false;
}

static bool resolve_fault_hook(void *context, ZyClass *meta, ZyMetaclassHooks *hooks, ZyError *error)
{
    (void)meta;
    (void)error;
    *hooks = (ZyMetaclassHooks){.context=context, .after_create=reject_after};
    return true;
}

static bool hook_fault_rollback(ZyHeap *heap)
{
    ZyClass *meta = NULL, *created = NULL;
    ZyMetaClassSpec meta_spec = {.name="Meta"};
    CHECK(zy_meta_class_create(heap, &meta_spec, NULL, NULL, &meta, NULL));
    HookFaultContext ctx = {.heap=heap};
    CHECK(zy_gc_add_root(heap, &ctx.pending));
    ZyMetaClassSpec spec = {.name="Rejected", .metaclass=meta, .span={.source_id=9}};
    ZyError diagnostic;
    CHECK(!zy_meta_class_create(heap, &spec, resolve_fault_hook, &ctx, &created, &diagnostic));
    CHECK(created == NULL && diagnostic.code == ZY_ERROR_VALUE && ctx.pending != NULL);
    CHECK(zy_meta_class_release(heap, meta));
    CHECK(zy_gc_collect(heap, NULL) && zy_heap_count(heap) == 1);
    ZyValue original = zy_from_object(ctx.pending), rethrown;
    CHECK(zy_fault_from_trigger(heap, original, (ZyDiagnosticSpan){0}, &rethrown) == ZY_FAULT_OK);
    CHECK(zy_value_identical(original, rethrown));
    CHECK(zy_fault_view(rethrown)->diagnostic.span.source_id == 9);
    const ZyHandler handler = {0, 3, 4, 0};
    const ZyFunction fn = {.name="caller", .handlers=&handler, .handler_count=1};
    ZyCallStack calls = {0};
    size_t top = 1;
    CHECK(zy_call_enter(&calls, &fn, 0, &top) == ZY_CALL_OK);
    zy_call_current(&calls)->ip = 2;
    CHECK(zy_call_unwind(&calls, 0, &top) && zy_call_current(&calls)->ip == 4);
    ZyGcObject *rescue_slot = rethrown.as.object;
    CHECK(zy_gc_add_root(heap, &rescue_slot));
    CHECK(zy_gc_remove_root(heap, &ctx.pending));
    CHECK(zy_gc_collect(heap, NULL) && zy_heap_count(heap) == 1);
    CHECK(rescue_slot == original.as.object);
    CHECK(zy_gc_remove_root(heap, &rescue_slot));
    CHECK(zy_gc_collect(heap, NULL) && zy_heap_count(heap) == 0);
    return true;
}
#endif

int main(int argc, char **argv)
{
    if (argc != 2) return 2;
    if (strcmp(argv[1], "real_oom") == 0) return allocation_failure() ? 0 : 1;
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    if (!heap) return 1;
    bool ok;
    if (strcmp(argv[1], "real_value_faults") == 0) ok = value_faults(heap);
    else if (strcmp(argv[1], "real_trigger_unwind") == 0) ok = trigger_and_unwind(heap);
#ifdef ZYRON_REAL_CLASS_FAULT_TEST
    else if (strcmp(argv[1], "real_hook_fault_rollback") == 0) ok = hook_fault_rollback(heap);
#endif
    else ok = false;
    zy_heap_destroy(heap);
    return ok ? 0 : 1;
}
