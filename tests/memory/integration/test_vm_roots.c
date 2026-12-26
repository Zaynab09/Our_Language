#include "memory/gc.h"
#include "support/check.h"
#include "zyron/execution.h"

#include <stdlib.h>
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
            ZY_CHECK(zy_is_text(value));
            const ZyText *text = zy_text_view(value);
            ZY_CHECK(text->bytes[text->length] == '\0');
            ++texts;
        }
    }
    ZY_CHECK(texts > 0 && zy_heap_count(module->heap) == texts);
    ZY_CHECK(zy_test_live_blocks() == live);
}

static void zy_run_with_loader(ZyBytecode *module, const char *expected,
                               ZyImport loader, void *context) {
    FILE *out = tmpfile();
    ZyExecError error = {0};
    ZY_CHECK(out);
    bool ok = zy_vm_run(module, out, loader, context, &error);
    if (!ok) fprintf(stderr, "%s at %zu\n", error.message, error.offset);
    ZY_CHECK(ok);
    rewind(out);
    char bytes[256];
    size_t n = fread(bytes, 1, sizeof bytes, out);
    ZY_CHECK(feof(out) && n == strlen(expected) && !memcmp(bytes, expected, n));
    ZY_CHECK(fclose(out) == 0);
}

static void zy_run_ok(ZyBytecode *module, const char *expected) {
    zy_run_with_loader(module, expected, NULL, NULL);
}

static bool zy_load_alias(void *context, const char *name, size_t *id, ZyExecError *error) {
    (void)error;
    size_t *calls = context;
    ZY_CHECK(!strcmp(name, *calls == 1 ? "alias" : "shared"));
    ++*calls;
    *id = ZY_EXEC_MAX_MODULES - 1;
    return true;
}

/* After rebinding shared, only the last slot of the import cache owns the
 * module. A dynamic string triggers GC before the alias is type-checked. */
static void zy_import_cache(void) {
    ZyBytecode *module = zy_compile(
        "use shared\n"
        "shared = nil\n"
        "buffer = \"a\" + \"b\"\n"
        "use alias\n"
        "ref: module = alias\n"
        "use shared\n"
        "show(shared == ref)\n");
    ZyProbe counter = {0};
    ZyProbe *slot = &counter;
    ZY_CHECK(zy_gc_add_source(module->heap, &slot, zy_probe));
    size_t live = zy_test_live_blocks();
    size_t calls = 0;
    zy_run_with_loader(module, "true\n", zy_load_alias, &calls);
    ZY_CHECK(calls == 3 && counter.calls >= 2);
    zy_check_pool(module, live);
    ZY_CHECK(zy_gc_remove_root(module->heap, &slot));
    zy_bytecode_free(module);
}

static void zy_run_traced(ZyBytecode *module, const char *expected) {
    ZyProbe counter = {0};
    ZyProbe *slot = &counter;
    ZY_CHECK(zy_gc_add_source(module->heap, &slot, zy_probe));
    size_t live = zy_test_live_blocks();
    zy_run_ok(module, expected);
    ZY_CHECK(counter.calls > 0);
    zy_check_pool(module, live);
    ZY_CHECK(zy_gc_remove_root(module->heap, &slot));
}

/* Fail each allocation on the way to a complete module. No partially
 * decoded heap, registered pool or chunk may survive a failed read. */
static ZyBytecode *zy_retry_read(FILE *file) {
    size_t baseline = zy_test_live_blocks();
    for (size_t allowed = 0; ; ++allowed) {
        ZY_CHECK(allowed < 256);
        ZyExecError error = {0};
        rewind(file);
        zy_test_fail_after(allowed);
        ZyBytecode *module = zy_bytecode_read(file, &error);
        zy_test_fail_never();
        if (module) {
            ZY_CHECK(allowed > 0);
            printf("ZYBC: recovered after %zu allocation failures\n", allowed);
            return module;
        }
        ZY_CHECK(error.message[0] && !ferror(file));
        ZY_CHECK(zy_test_live_blocks() == baseline);
    }
}

/* Run in two independent heaps. Drop the compiler's module before reading
 * the bytecode to expose any ownership accidentally shared by the two. */
static void zy_round_trip(const char *source, const char *expected) {
    size_t baseline = zy_test_live_blocks();
    /* The compiled module must not borrow the parser's source buffer. */
    size_t bytes = strlen(source) + 1;
    char *input = malloc(bytes);
    ZY_CHECK(input);
    memcpy(input, source, bytes);
    ZyBytecode *module = zy_compile(input);
    free(input);
    zy_run_traced(module, expected);
    FILE *file = tmpfile();
    ZyExecError error = {0};
    ZY_CHECK(file && zy_bytecode_write(file, module, &error));
    zy_bytecode_free(module);
    ZY_CHECK(zy_test_live_blocks() == baseline);
    module = zy_retry_read(file);
    ZY_CHECK(fclose(file) == 0);
    ZY_CHECK(zy_gc_collect(module->heap, NULL));
    zy_run_traced(module, expected);
    zy_bytecode_free(module);
    ZY_CHECK(zy_test_live_blocks() == baseline);
}

static void zy_suspended_roots(void) {
    /* The suspended generator is the only owner of the cyclic list. */
    zy_round_trip(
        "func labels(x):\n"
        "    ring = [nil, x + \"!\"]\n"
        "    ring[0] = ring\n"
        "    emit x\n"
        "    emit ring[0][1]\n"
        "async func pause():\n"
        "    give \"tick\"\n"
        "stream = labels(\"go\")\n"
        "show(next(stream))\n"
        "show(await pause())\n"
        "show(next(stream))\n", "go\ntick\ngo!\n");
    /* A closure returned through ensure still owns its captured cell. */
    zy_round_trip(
        "async func tick():\n"
        "    give \"!\"\n"
        "async func make(label):\n"
        "    func read():\n"
        "        give label\n"
        "    attempt:\n"
        "        trigger label + \"?\"\n"
        "    rescue:\n"
        "        label = label + await tick()\n"
        "        give read\n"
        "    ensure:\n"
        "        label = label + await tick()\n"
        "saved = await make(\"ok\")\n"
        "show(saved())\n", "ok!!\n");
    /* A cancelled task runs cleanup once. Its result survives another
     * suspension even after the first caller has discarded the value. */
    zy_round_trip(
        "async func step():\n"
        "    give \"done\"\n"
        "async func wait_for_step():\n"
        "    data = \"still\" + \" here\"\n"
        "    attempt:\n"
        "        await step()\n"
        "    rescue:\n"
        "        give data\n"
        "    ensure:\n"
        "        show(await step())\n"
        "job = wait_for_step()\n"
        "await step()\n"
        "cancel(job)\n"
        "show(await job)\n"
        "await step()\n"
        "show(await job, cancel(job))\n", "done\nstill here\nstill here false\n");
    /* The class joins a cycle after publication. An invalid await fails at
     * runtime and the class attribute must still be live during rescue. */
    zy_round_trip(
        "async func tick():\n"
        "    give \"!\"\n"
        "blueprint Audit:\n"
        "    func after_create(this, cls):\n"
        "        cls.labels = [nil, \"k\" + \"ept\"]\n"
        "blueprint Box(meta=Audit):\n"
        "    null\n"
        "Box.labels[0] = Box\n"
        "attempt:\n"
        "    bad: text = await 1\n"
        "rescue:\n"
        "    show(Box.labels[0].labels[1] + await tick())\n", "kept!\n");
    /* A rejected assignment must preserve the previous list across await.
     * Its dynamic text contains NUL. The rune U+04B7 is stored inline. */
    zy_round_trip(
        "async func echo(x):\n"
        "    give x\n"
        "letter: rune = '\xD2\xB7'\n"
        "held: list = [\"a\\0\" + \"b\", letter, '\\0', \"\"]\n"
        "attempt:\n"
        "    held = await echo(7)\n"
        "rescue:\n"
        "    show(await echo(held))\n",
        "[\"a\\0b\", '\xD2\xB7', '\\0', \"\"]\n");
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
    zy_import_cache();
    ZY_CHECK(zy_test_live_blocks() == 0);
    puts("VM GC: import cache, alias and module cleanup passed");
    zy_suspended_roots();
    puts("VM GC: cyclic generator, closure, cancellation, metaclass and typed list passed twice");
    size_t failures = zy_allocation_failures();
    ZY_CHECK(zy_test_live_blocks() == 0);
    printf("VM GC: recursion, retry, runtime error, %zu allocation failures, zero live blocks\n",
           failures);
    return 0;
}
