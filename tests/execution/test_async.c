#include "zyron/bytecode.h"
#include "memory/gc.h"

#include <assert.h>
#include <string.h>

static ZyBytecode *compile(const char *source)
{
    ZyExecError error = {0};
    ZyBytecode *m = zy_compile_source(source, strlen(source), &error);
    if (!m) fprintf(stderr, "%s at %zu\n", error.message, error.offset);
    assert(m);
    return m;
}

/* Re-use the same compiled module: no native task, handler or suspended
 * frame may remain registered on its heap after a success or a failure. */
static void repeat(ZyBytecode *m, const char *output, const char *failure)
{
    assert(zy_gc_collect(m->heap, NULL));
    size_t baseline = zy_heap_count(m->heap);
    for (size_t i = 0; i < 3; i++) {
        ZyExecError error = {0};
        FILE *out = tmpfile();
        assert(out);
        bool ok = zy_vm_run(m, out, NULL, NULL, i == 2 ? NULL : &error);
        if (ok != (failure == NULL)) fprintf(stderr, "unexpected result: %s\n", error.message);
        assert(ok == (failure == NULL));
        if (failure && i != 2) assert(strstr(error.message, failure));
        rewind(out);
        char bytes[128];
        size_t n = fread(bytes, 1, sizeof bytes, out);
        assert(feof(out) && n == strlen(output) && !memcmp(bytes, output, n));
        fclose(out);
        assert(zy_gc_collect(m->heap, NULL));
        assert(zy_heap_count(m->heap) == baseline);
    }
    zy_bytecode_free(m);
}

/* Bare rescue has no name. Store its incoming object in a private slot to
 * compare two deliveries: a direct await, then a late await via an async
 * function that suspends in ensure and rethrows the pending fault. */
static void identity(void)
{
    ZyBytecode *m = compile(
        "async func fail():\n    trigger \"original\"\n"
        "async func tick():\n    give \"ab\" + \"cd\"\n"
        "async func proxy(t):\n    attempt:\n        give await t\n"
        "    ensure:\n        await tick()\n");
    assert(m->chunk_count == 4);
    ZyChunk *c = &m->chunks[0];
    c->size = 0;
    c->fn.local_count = 6;
    for (uint32_t i = 0; i < 3; i++) {
        assert(zy_emit(c, ZY_BC_LOAD_FUNC, i + 1));
        assert(zy_emit(c, ZY_BC_STORE, i));
    }
    assert(zy_emit(c, ZY_BC_LOAD, 0));
    assert(zy_emit(c, ZY_BC_CALL, 0));
    assert(zy_emit(c, ZY_BC_STORE, 3));
    for (uint32_t i = 0; i < 2; i++) {
        size_t start = c->size;
        assert(zy_emit(c, ZY_BC_ATTEMPT, 0));
        if (i) assert(zy_emit(c, ZY_BC_LOAD, 2));
        assert(zy_emit(c, ZY_BC_LOAD, 3));
        if (i) assert(zy_emit(c, ZY_BC_CALL, 1));
        assert(zy_emit(c, ZY_BC_AWAIT, 0));
        assert(zy_emit(c, ZY_BC_POP, 0));
        assert(zy_emit(c, ZY_BC_HALT, 0));
        zy_write_u32(c->code + start + 1, (uint32_t)c->size);
        assert(zy_emit(c, ZY_BC_STORE, 4 + i));
    }
    assert(zy_emit(c, ZY_BC_LOAD_SHOW, 0));
    assert(zy_emit(c, ZY_BC_LOAD, 4));
    assert(zy_emit(c, ZY_BC_LOAD, 5));
    assert(zy_emit(c, ZY_BC_EQ, 0));
    assert(zy_emit(c, ZY_BC_CALL, 1));
    assert(zy_emit(c, ZY_BC_POP, 0));
    assert(zy_emit(c, ZY_BC_HALT, 0));
    repeat(m, "true\n", NULL);
}

int main(void)
{
    identity();
    repeat(compile("async func tick():\n    give 1\n"
                   "async func stop_me():\n    attempt:\n        await tick()\n"
                   "    ensure:\n        show(await tick())\n"
                   "a = stop_me()\nawait tick()\ncancel(a)\nawait a\n"),
           "1\n", "CancelledError");
    repeat(compile("async func inner():\n    trigger \"orphan\"\ninner()\n"),
           "", "RuntimeError: orphan");
    repeat(compile("async func later():\n    show(1)\nlater()\ntrigger \"stop\"\n"),
           "", "RuntimeError: stop");
    repeat(compile("async func sum(n):\n    when n == 0:\n        give 0\n"
                   "    give 1 + await sum(n - 1)\nshow(await sum(30))\n"),
           "30\n", NULL);
    repeat(compile("func deep(n):\n    when n == 0:\n        give 1 / 0\n"
                   "    give n + deep(n - 1)\nasync func fail():\n    deep(100)\n"
                   "attempt:\n    await fail()\nrescue:\n    show(42)\n"),
           "42\n", NULL);
    return 0;
}
