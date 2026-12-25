#include "memory/gc.h"
#include "support/check.h"
#include "zyron/execution.h"

#include <string.h>

/* Build this test with ZY_EXEC_GC_BUDGET=1. Count actual collections, not
 * just requests. A failed trace must stop execution without a partial sweep. */
typedef struct {
    size_t calls;
    bool abort;
} ZyProbe;

static void zy_probe(const void *source, ZyVisit visit, void *context) {
    (void)visit;
    /* The registered slot is read-only, the counter it points to is ours. */
    ZyProbe *probe = *(ZyProbe *const *)source;
    ++probe->calls;
    if (probe->abort) zy_gc_abort_trace(context);
}

static ZyBytecode *zy_compile(const char *source) {
    ZyExecError error = {0};
    ZyBytecode *module = zy_compile_source(source, strlen(source), &error);
    if (!module) fprintf(stderr, "%s at %zu\n", error.message, error.offset);
    ZY_CHECK(module && zy_gc_collect(module->heap, NULL));
    return module;
}

/* Collection after each exit also exercises removal of the VM's stack
 * descriptor. The only objects left must be the original text constants. */
static void zy_check_pool(ZyBytecode *module, size_t live) {
    ZY_CHECK(zy_gc_collect(module->heap, NULL));
    size_t texts = 0;
    for (size_t i = 0; i < module->constant_count; ++i) {
        ZyValue value = module->constants[i];
        if (value.tag == ZY_VALUE_OBJECT) {
            ZY_CHECK(zy_is_text(value) && zy_text_view(value)->length > 0);
            ++texts;
        }
    }
    ZY_CHECK(texts > 0 && zy_heap_count(module->heap) == texts);
    ZY_CHECK(zy_test_live_blocks() == live);
}

static void zy_run_ok(ZyBytecode *module, const char *expected) {
    FILE *out = tmpfile();
    ZyExecError error = {0};
    ZY_CHECK(out && zy_vm_run(module, out, NULL, NULL, &error));
    rewind(out);
    char bytes[256];
    size_t n = fread(bytes, 1, sizeof bytes, out);
    ZY_CHECK(feof(out) && n == strlen(expected) && !memcmp(bytes, expected, n));
    ZY_CHECK(fclose(out) == 0);
}

static void zy_active_frames(void) {
    /* Force stack growth. Each caller needs its own heap string after return. */
    ZyBytecode *module = zy_compile(
        "func nest(n):\n"
        "    s = \"a\" + \"b\"\n"
        "    when n == 0:\n"
        "        give s\n"
        "    give nest(n - 1) + s\n"
        "show(nest(60))\n");
    ZyProbe counter = {0};
    ZyProbe *slot = &counter;
    ZY_CHECK(zy_gc_add_source(module->heap, &slot, zy_probe));
    size_t live = zy_test_live_blocks();
    char expected[124];
    for (size_t i = 0; i < 61; ++i) memcpy(expected + 2 * i, "ab", 2);
    expected[122] = '\n';
    expected[123] = '\0';
    for (size_t i = 0; i < 2; ++i) {
        counter.calls = 0;
        zy_run_ok(module, expected);
        ZY_CHECK(counter.calls >= 61);
        zy_check_pool(module, live);
    }
    counter.abort = true;
    FILE *out = tmpfile();
    ZyExecError error = {0};
    ZY_CHECK(out && !zy_vm_run(module, out, NULL, NULL, &error));
    ZY_CHECK(strstr(error.message, "GC failed") && ftell(out) == 0);
    ZY_CHECK(fclose(out) == 0);
    counter.abort = false;
    zy_check_pool(module, live);
    ZY_CHECK(zy_gc_remove_root(module->heap, &slot));
    zy_run_ok(module, expected);
    zy_bytecode_free(module);
}

static void zy_error_exit(void) {
    ZyBytecode *module = zy_compile(
        "func fail(x):\n    local = x + \"!\"\n    give 1 / 0\nfail(\"text\")\n");
    size_t live = zy_test_live_blocks();
    for (size_t i = 0; i < 2; ++i) {
        FILE *out = tmpfile();
        ZyExecError error = {0};
        ZY_CHECK(out && !zy_vm_run(module, out, NULL, NULL, &error));
        ZY_CHECK(strstr(error.message, "ZeroDivisionError") && ftell(out) == 0);
        ZY_CHECK(fclose(out) == 0);
        zy_check_pool(module, live);
    }
    zy_bytecode_free(module);
}

static size_t zy_allocation_failures(void) {
    ZyBytecode *module = zy_compile("func f(x):\n    give x + \"!\"\nshow(f(\"ok\"))\n");
    size_t live = zy_test_live_blocks();
    size_t allowed = 0;
    for (;; ++allowed) {
        FILE *out = tmpfile();
        ZyExecError error = {0};
        ZY_CHECK(out && allowed < 128);
        zy_test_fail_after(allowed);
        bool ok = zy_vm_run(module, out, NULL, NULL, &error);
        zy_test_fail_never();
        ZY_CHECK(fclose(out) == 0);
        zy_check_pool(module, live);
        if (ok) break;
        ZY_CHECK(strstr(error.message, "MemoryError"));
    }
    ZY_CHECK(allowed > 0);
    zy_run_ok(module, "ok!\n");
    zy_check_pool(module, live);
    zy_bytecode_free(module);
    return allowed;
}

int main(void) {
    zy_test_start();
    zy_active_frames();
    ZY_CHECK(zy_test_live_blocks() == 0);
    zy_error_exit();
    ZY_CHECK(zy_test_live_blocks() == 0);
    size_t failures = zy_allocation_failures();
    ZY_CHECK(zy_test_live_blocks() == 0);
    printf("VM GC: recursion, retry, runtime error, %zu allocation failures, zero live blocks\n",
           failures);
    return 0;
}
