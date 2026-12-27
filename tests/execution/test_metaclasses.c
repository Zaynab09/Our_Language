#include "zyron/bytecode.h"
#include "memory/gc.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

/* Only the module's own objects may survive a run, even if a hook failed. */
static void run_twice(ZyBytecode *module, const char *expected, const char *failure)
{
    assert(zy_gc_collect(module->heap, NULL));
    size_t baseline = zy_heap_count(module->heap);
    for (int i = 0; i < 2; i++) {
        ZyExecError error = {0};
        FILE *out = tmpfile();
        assert(out);
        bool ok = zy_vm_run(module, out, NULL, NULL, &error);
        bool matched = failure ? !ok && strstr(error.message, failure) : ok;
        if (!matched) fprintf(stderr, "expected %s, got %s\n", failure ? failure : "success",
                              ok ? "success" : error.message);
        assert(matched);
        rewind(out);
        char bytes[256];
        size_t n = fread(bytes, 1, sizeof bytes - 1, out);
        bytes[n] = '\0';
        if (strcmp(bytes, expected)) fprintf(stderr, "expected [%s], got [%s]\n", expected, bytes);
        assert(feof(out) && n == strlen(expected) && !memcmp(bytes, expected, n));
        fclose(out);
        assert(zy_gc_collect(module->heap, NULL));
        assert(zy_heap_count(module->heap) == baseline);
    }
}

static void check(const char *source, const char *expected, const char *failure)
{
    ZyExecError error = {0};
    ZyBytecode *module = zy_compile_source(source, strlen(source), &error);
    if (!module) fprintf(stderr, "%s at %zu\n%s", error.message, error.offset, source);
    assert(module);
    run_twice(module, expected, failure);

    FILE *file = tmpfile();
    assert(file && zy_bytecode_write(file, module, &error));
    zy_bytecode_free(module);
    rewind(file);
    module = zy_bytecode_read(file, &error);
    fclose(file);
    assert(module);
    run_twice(module, expected, failure);
    zy_bytecode_free(module);
}

static void rejected_hook(const char *methods)
{
    char source[512];
    int n = snprintf(source, sizeof source, "blueprint Meta:\n%s"
                     "blueprint User(meta=Meta):\n    null\n", methods);
    assert(n > 0 && (size_t)n < sizeof source);
    check(source, "", "RuntimeError: original");

    /* Failed creation must leave an existing binding untouched. */
    n = snprintf(source, sizeof source, "blueprint Meta:\n%s"
                 "User = \"unchanged\"\nattempt:\n"
                 "    blueprint User(meta=Meta):\n        null\n"
                 "    show(\"unreachable\")\nrescue:\n    show(User)\nshow(\"done\")\n", methods);
    assert(n > 0 && (size_t)n < sizeof source);
    check(source, "unchanged\ndone\n", NULL);
}

/* Bare rescue has no source-level binding yet. Use bytecode to keep the
 * first Fault in slot 0, rethrow it inside the hook, and compare by identity
 * in the outer rescue. Reconstructing an equivalent Fault would print false. */
static void fault_identity(void)
{
    const char source[] = "saved = \"original\"\n"
                          "blueprint Meta:\n"
                          "    func after_create(this, cls):\n"
                          "        attempt:\n            trigger saved\n"
                          "        ensure:\n            cls.message = \"a\" + \"b\"\n"
                          "blueprint User(meta=Meta):\n    null\n";
    ZyExecError error = {0};
    ZyBytecode *m = zy_compile_source(source, sizeof source - 1, &error);
    assert(m && m->chunk_count == 2);
    ZyChunk *c = &m->chunks[0];
    /* Keep the compiler's class operands, including their source positions. */
    ZyChunk original = *c;
    c->code = NULL;
    c->size = c->capacity = 0;
    assert(zy_emit(c, ZY_BC_ATTEMPT, 0));
    ZyInstruction ins;
    assert(zy_decode(&original, 0, &ins) && ins.op == ZY_BC_LOAD_CONST);
    assert(zy_emit(c, ins.op, ins.argument)); /* "original" */
    assert(zy_emit(c, ZY_BC_TRIGGER, 0));
    zy_write_u32(c->code + 1, (uint32_t)c->size);
    size_t handler = 0;
    for (size_t ip = ins.next; ip < original.size; ip = ins.next) {
        assert(zy_decode(&original, ip, &ins));
        assert(zy_emit(c, ins.op, ins.argument));
        if (ins.op == ZY_BC_STORE && ins.argument == 1) {
            handler = c->size;
            assert(zy_emit(c, ZY_BC_ATTEMPT, 0));
        }
        if (handler && ins.op == ZY_BC_BUILD_CLASS) break;
    }
    free(original.code);
    assert(handler && ins.op == ZY_BC_BUILD_CLASS);
    assert(zy_emit(c, ZY_BC_POP, 0));
    assert(zy_emit(c, ZY_BC_HALT, 0));
    zy_write_u32(c->code + handler + 1, (uint32_t)c->size);
    assert(zy_emit(c, ZY_BC_STORE, 2));
    assert(zy_emit(c, ZY_BC_LOAD_SHOW, 0));
    assert(zy_emit(c, ZY_BC_LOAD, 0));
    assert(zy_emit(c, ZY_BC_LOAD, 2));
    assert(zy_emit(c, ZY_BC_EQ, 0));
    assert(zy_emit(c, ZY_BC_CALL, 1));
    assert(zy_emit(c, ZY_BC_POP, 0));
    assert(zy_emit(c, ZY_BC_HALT, 0));
    run_twice(m, "true\n", NULL);
    zy_bytecode_free(m);
}

static void ensure_paths(void)
{
    check("func fail():\n    give 1 / 0\n"
          "blueprint Meta:\n"
          "    func after_create(this, cls):\n"
          "        attempt:\n            fail()\n"
          "        ensure:\n            show(\"hook\")\n"
          "attempt:\n    blueprint User(meta=Meta):\n        null\n"
          "rescue:\n    show(\"caught\")\n"
          "ensure:\n    show(\"done\")\n", "hook\ncaught\ndone\n", NULL);
    check("blueprint Meta:\n"
          "    func before_create(this, name):\n"
          "        attempt:\n            trigger \"first\"\n"
          "        ensure:\n            trigger \"replacement\"\n"
          "blueprint User(meta=Meta):\n    null\n", "", "RuntimeError: replacement");
    check("func result():\n    attempt:\n        attempt:\n"
          "            give \"a\" + \"b\"\n"
          "        ensure:\n            show(1)\n"
          "    ensure:\n        show(2)\nshow(result())\n", "1\n2\nab\n", NULL);
    check("func result():\n    attempt:\n        trigger \"first\"\n"
          "    rescue:\n        give 7\n    ensure:\n        show(1)\n"
          "show(result())\n", "1\n7\n", NULL);
    check("i = 0\nuntil i == 3:\n    attempt:\n        i += 1\n"
          "        when i == 1:\n            skip\n        stop\n"
          "    ensure:\n        show(i)\n", "1\n2\n", NULL);
    check("attempt:\n    until false:\n        stop\n    show(1)\n"
          "ensure:\n    show(2)\n", "1\n2\n", NULL);
    check("attempt:\n    trigger \"first\"\nrescue:\n    trigger \"second\"\n"
          "ensure:\n    show(3)\n", "3\n", "RuntimeError: second");
}

static void instances(void)
{
    check("blueprint User:\n"
          "    prefix = \"Hello\"\n"
          "    func init(this, name: text):\n        this.name = name\n        give 77\n"
          "    func greet(this):\n        show(this.prefix, this.name)\n"
          "blueprint Admin(User):\n    prefix = \"Hi\"\n"
          "a: instance = User(\"Ali\")\nb = Admin(\"Bob\")\n"
          "a.greet()\nsaved = b.greet\nb.name = \"B\"\nb = nil\nsaved()\n"
          "a.count = 21\na.count *= 2\nshow(a.name, a.count, type(a), type(saved))\n"
          "show(a.init(\"New\"), a.name)\n",
          "Hello Ali\nHi B\nAli 42 instance callable\n77 New\n", NULL);
    check("func maker(step):\n    blueprint Counter:\n"
          "        func init(this, value):\n            this.x = value + step\n"
          "        func count(this):\n            this.x += step\n            give this.x\n"
          "    give Counter\n"
          "read = maker(2)(38).count\nshow(read(), read())\n", "42 44\n", NULL);
    check("blueprint Plain:\n    x = 1\np = Plain()\np.x += 2\nshow(p.x, Plain.x)\n"
          "p.x = nil\nshow(p.x, Plain().x)\n", "3 1\nnil 1\n", NULL);
    check("blueprint C:\n    func init(this):\n        trigger \"oops\"\n"
          "saved = 12\nattempt:\n    saved = C()\nrescue:\n    show(saved)\n",
          "12\n", NULL);
    check("blueprint C:\n    null\nC(1)\n", "", "expects 0 arguments");
    check("blueprint C:\n    null\nshow(C().missing)\n", "", "AttributeError");
    check("blueprint C:\n    init = 1\nC()\n", "", "init must be a method");
    check("blueprint C:\n    func init(this, x: text):\n        null\nC(1)\n",
          "", "expected text, got whole");
    check("blueprint C:\n    func f(this, x):\n        null\nC().f()\n", "", "expects 1");
    check("blueprint C:\n    func init(this):\n        emit 1\nC()\n", "", "synchronous");
    check("blueprint M:\n    func after_create(this, cls):\n        cls()\n"
          "blueprint C(meta=M):\n    null\n", "", "unfinished class");
}

int main(void)
{
    instances();
    fault_identity();
    ensure_paths();
    check("start = 40\nblueprint Audit:\n"
          "    func after_create(this, cls):\n        cls.count = cls.count + 1\n"
          "blueprint User(meta=Audit):\n    count = start + 1\n    title = \"User\"\n"
          "show(User.count, User.title, start)\n", "42 User 40\n", NULL);
    check("blueprint Plain:\n    null\nPlain.flag = 41\n"
          "blueprint Child(Plain):\n    null\nChild.flag = Child.flag + 1\n"
          "show(Plain.flag, Child.flag)\n", "41 42\n", NULL);

    check("blueprint Meta:\n"
          "    func before_create(this, name):\n        show(name)\n"
          "    func after_create(this, cls):\n        cls.ready = 42\n"
          "blueprint Audit(Meta):\n"
          "    func after_create(this, cls):\n        cls.ready = 43\n"
          "blueprint User(meta=Meta):\n    null\n"
          "blueprint Child(User):\n    null\n"
          "blueprint Same(User, meta=Meta):\n    null\n"
          "blueprint Special(User, meta=Audit):\n    null\n"
          "blueprint Leaf(Special):\n    null\n"
          "show(User.ready, Child.ready, Same.ready, Special.ready, Leaf.ready)\n",
          "User\nChild\nSame\nSpecial\nLeaf\n42 42 42 43 43\n", NULL);

    check("blueprint Meta:\n    null\nblueprint Other:\n"
          "    func before_create(this, name):\n        show(\"unreachable\")\n"
          "blueprint Base(meta=Meta):\n    null\n"
          "blueprint Bad(Base, meta=Other):\n    null\n", "", "MetaclassError");
    check("bad = 1\nblueprint Bad(meta=bad):\n    null\n", "", "TypeError");
    check("bad = 1\nblueprint Bad(bad):\n    null\n", "", "TypeError");

    /* The second callback is selected before the first runs. An allocation
     * after replacing it forces a collection with ZY_EXEC_GC_BUDGET=1. */
    check("blueprint Meta:\n"
          "    func before_create(this, name):\n"
          "        this.after_create = nil\n        show(name + \"!\")\n"
          "    func after_create(this, cls):\n        cls.ready = 1\n"
          "blueprint First(meta=Meta):\n    null\nshow(First.ready)\n"
          "blueprint Second(meta=Meta):\n    null\n", "First!\n1\n", "TypeError");
    check("blueprint Meta:\n"
          "    func after_create(this, cls):\n        this.leak = cls\n"
          "blueprint User(meta=Meta):\n    null\n", "", "MetaclassError");
    check("xs = []\nsave = xs.append\nblueprint Meta:\n"
          "    func after_create(this, cls):\n        save(cls)\n"
          "blueprint User(meta=Meta):\n    null\n", "", "MetaclassError");
    check("m = {}\nblueprint Meta:\n"
          "    func after_create(this, cls):\n        m.set(\"leak\", cls)\n"
          "blueprint User(meta=Meta):\n    null\n", "", "MetaclassError");
    check("s = set()\nblueprint Meta:\n"
          "    func after_create(this, cls):\n        s.add(cls)\n"
          "blueprint User(meta=Meta):\n    null\n", "", "MetaclassError");
    check("xs = []\nblueprint Meta:\n    after_create = xs.insert\n"
          "blueprint User(meta=Meta):\n    null\n", "", "TypeError");
    check("blueprint Meta:\n"
          "    func before_create(this):\n        show(\"unreachable\")\n"
          "blueprint User(meta=Meta):\n    null\n", "", "TypeError");
    check("blueprint Plain:\n    null\nshow(Plain.missing)\n", "", "AttributeError");
    /* Grow the operand stack inside both callbacks. The namespace and
     * outer frame must still be valid after reallocating the stack. */
    check("func descend(n):\n    when n == 0:\n        give 7\n    give descend(n - 1)\n"
          "blueprint Meta:\n"
          "    func before_create(this, name):\n        show(name, descend(80))\n"
          "    func after_create(this, cls):\n        cls.result = descend(180)\n"
          "blueprint User(meta=Meta):\n    func marker(this):\n        give this.result\n"
          "show(User.marker(User))\n", "User 7\n7\n", NULL);
    /* Only the innermost matching rescue runs. Rethrowing in it then
     * reaches the surrounding block. */
    check("attempt:\n    attempt:\n        trigger \"one\"\n"
          "    rescue:\n        show(1)\n        trigger \"two\"\n"
          "rescue:\n    show(2)\n", "1\n2\n", NULL);
    check("blueprint Meta:\n"
          "    func after_create(this, cls):\n"
          "        blueprint Inner(meta=Meta):\n            null\n"
          "blueprint User(meta=Meta):\n    null\n", "", "RecursionError");
    check("blueprint Meta:\n"
          "    func before_create(this, name):\n"
          "        attempt:\n            trigger name\n"
          "        rescue:\n            show(name)\n"
          "    func after_create(this, cls):\n        show(1 / 0)\n"
          "attempt:\n    blueprint User(meta=Meta):\n        null\n"
          "rescue:\n    show(\"caught outside\")\n", "User\ncaught outside\n", NULL);

    rejected_hook("    func before_create(this, name):\n        trigger \"original\"\n"
                  "    func after_create(this, cls):\n        show(\"unreachable\")\n");
    rejected_hook("    func after_create(this, cls):\n"
                  "        cls.ready = 42\n        trigger \"original\"\n");
    return 0;
}
