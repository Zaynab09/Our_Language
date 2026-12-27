#include "support/check.h"
#include "zyron/execution.h"
#include "memory/gc.h"

#include <string.h>

static bool resolve(void *context, const ZyBytecode *from, const char *name,
                    ZyModuleSource *result, ZyExecError *error)
{
    (void)error;
    ZY_CHECK(context && from != context && !strcmp(name, "people"));
    *result = (ZyModuleSource){context, "people.zy"};
    return true;
}

/* Linker-wrapped allocation failures exercise the real scheduler, paused
 * frames, captured locals, and cleanup at each VM allocation boundary. */
static void check_allocations(const char *name, const char *source, const char *dependency)
{
    ZyExecError error = {0};
    ZyBytecode *m = zy_compile_source(source, strlen(source), &error);
    ZY_CHECK(m && zy_gc_collect(m->heap, NULL));
    ZyBytecode *library = NULL;
    FILE *input = tmpfile();
    ZY_CHECK(input && fputs("Ali\n", input) != EOF);
    if (dependency) {
        library = zy_compile_source(dependency, strlen(dependency), &error);
        ZY_CHECK(library && zy_gc_collect(library->heap, NULL));
    }
    size_t live = zy_test_live_blocks(), baseline = zy_heap_count(m->heap);
    size_t allowed = 0;
    for (;; allowed++) {
        FILE *out = tmpfile();
        ZY_CHECK(out && allowed < 512);
        rewind(input);
        error = (ZyExecError){0};
        zy_test_fail_after(allowed);
        bool ok = library ? zy_vm_execute(m, input, out, resolve, library, &error)
                          : zy_vm_run(m, out, NULL, NULL, &error);
        zy_test_fail_never();
        ZY_CHECK(!fclose(out) && zy_gc_collect(m->heap, NULL));
        ZY_CHECK(zy_heap_count(m->heap) == baseline && zy_test_live_blocks() == live);
        if (ok) break;
        if (!strstr(error.message, "MemoryError"))
            fprintf(stderr, "failure %zu: %s\n", allowed, error.message);
        ZY_CHECK(strstr(error.message, "MemoryError"));
    }
    ZY_CHECK(!fclose(input));
    zy_bytecode_free(library);
    zy_bytecode_free(m);
    ZY_CHECK(allowed > 0 && !zy_test_live_blocks());
    printf("%s VM: %zu allocation failures, zero live blocks\n", name, allowed);
}

int main(void)
{
    zy_test_start();
    check_allocations("async",
        "func build(prefix):\n"
        "    async func worker():\n"
        "        attempt:\n            give prefix + await query()\n"
        "        ensure:\n            await query()\n"
        "    give worker\n"
        "async func query():\n    give \"o\" + \"k\"\n"
        "show(await build(\"answer \")())\n", NULL);
    check_allocations("iteration",
        "func items(xs):\n"
        "    cycle x within xs:\n"
        "        emit [x, x + 1]\n"
        "cycle pair within items(span(1, 4)):\n"
        "    pair[0] += pair[1]\n"
        "    show(next(iter(pair)))\n", NULL);
    check_allocations("collection methods",
        "xs = []\nadd = xs.append\nadd(\"a\" + \"b\")\nxs.insert(0, add)\n"
        "m = {}\nm.set(\"xs\", xs)\ns = set()\ns.add(m.get(\"xs\")[1])\n"
        "show(xs.len(), m.has(\"xs\"), s.has(\"ab\"))\n"
        "xs.remove(1)\nm.remove(\"xs\")\ns.remove(\"ab\")\n", NULL);
    check_allocations("typed vectors",
        "func copy(v: vector[text]):\n    give v[::-1]\n"
        "v: vector[text] = [\"a\" + \"b\", \"x\"]\n"
        "w: vector[text] = copy(v)\nw[0] = v[0] + \"!\"\n"
        "empty: vector[text] = w[0:0]\nshow(w, len(empty))\n", NULL);
    check_allocations("linked instances and collections",
        "use people\nuser = people.User(input(\"Name: \"))\n"
        "data = {\"name\": user.greet(), (1, 2): [1, 2, 3]}\n"
        "show(data[\"name\"][::-1], data[(1, 2)][:2], (1, 2)[::-1], {1, 1}, set([user]))\n",
        "prefix = \"Hello \"\nblueprint User:\n"
        "    func init(this, name):\n        this.name = name\n"
        "    func greet(this):\n        give prefix + this.name\n");
    return 0;
}
