#include "support/check.h"
#include "zyron/execution.h"
#include "memory/gc.h"

#include <string.h>

/* Linker-wrapped allocation failures exercise the real scheduler, paused
 * frames, captured locals, and cleanup at each VM allocation boundary. */
int main(void)
{
    const char source[] =
        "func build(prefix):\n"
        "    async func worker():\n"
        "        attempt:\n            give prefix + await query()\n"
        "        ensure:\n            await query()\n"
        "    give worker\n"
        "async func query():\n    give \"o\" + \"k\"\n"
        "show(await build(\"answer \")())\n";
    zy_test_start();
    ZyExecError error = {0};
    ZyBytecode *m = zy_compile_source(source, sizeof source - 1, &error);
    ZY_CHECK(m && zy_gc_collect(m->heap, NULL));
    size_t live = zy_test_live_blocks(), baseline = zy_heap_count(m->heap);
    size_t allowed = 0;
    for (;; allowed++) {
        FILE *out = tmpfile();
        ZY_CHECK(out && allowed < 512);
        error = (ZyExecError){0};
        zy_test_fail_after(allowed);
        bool ok = zy_vm_run(m, out, NULL, NULL, &error);
        zy_test_fail_never();
        ZY_CHECK(!fclose(out) && zy_gc_collect(m->heap, NULL));
        ZY_CHECK(zy_heap_count(m->heap) == baseline && zy_test_live_blocks() == live);
        if (ok) break;
        if (!strstr(error.message, "MemoryError"))
            fprintf(stderr, "failure %zu: %s\n", allowed, error.message);
        ZY_CHECK(strstr(error.message, "MemoryError"));
    }
    zy_bytecode_free(m);
    ZY_CHECK(allowed > 0 && !zy_test_live_blocks());
    printf("async VM: %zu allocation failures, zero live blocks\n", allowed);
    return 0;
}
