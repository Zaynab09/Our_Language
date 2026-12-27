#include "zyron/bytecode.h"
#include "memory/gc.h"

#include <assert.h>
#include <string.h>

static ZyBytecode *compile(const char *source)
{
    ZyExecError error = {0};
    ZyBytecode *m = zy_compile_source(source, strlen(source), &error);
    if (!m) fprintf(stderr, "%s at %zu\n%s", error.message, error.offset, source);
    assert(m);
    return m;
}

static void output(ZyBytecode *m, const char *expected)
{
    FILE *file = tmpfile();
    ZyExecError error = {0};
    assert(file);
    bool ok = zy_vm_run(m, file, NULL, NULL, &error);
    if (!ok) fprintf(stderr, "%s at %zu\n", error.message, error.offset);
    assert(ok);
    rewind(file);
    char bytes[256];
    size_t count = fread(bytes, 1, sizeof bytes - 1, file);
    bytes[count] = '\0';
    if (strcmp(bytes, expected)) fprintf(stderr, "expected [%s], got [%s]\n", expected, bytes);
    assert(feof(file) && count == strlen(expected) && !memcmp(bytes, expected, count));
    fclose(file);
}

static void example(const char *source, const char *expected)
{
    ZyBytecode *m = compile(source);
    output(m, expected);
    zy_bytecode_free(m);
}

static void compile_error(const char *source, const char *message)
{
    ZyExecError error = {0};
    assert(!zy_compile_source(source, strlen(source), &error));
    if (!strstr(error.message, message)) fprintf(stderr, "%s\n", error.message);
    assert(error.offset < strlen(source) && strstr(error.message, message));
}

static void runtime_error(const char *source, const char *message)
{
    ZyBytecode *m = compile(source);
    FILE *file = tmpfile();
    ZyExecError error = {0};
    assert(file && !zy_vm_run(m, file, NULL, NULL, &error));
    if (!strstr(error.message, message)) fprintf(stderr, "%s\n", error.message);
    assert(strstr(error.message, message));
    assert(zy_gc_collect(m->heap, NULL)); /* no stale VM root after failure */
    fclose(file);
    zy_bytecode_free(m);
}

/* The embedding API can still type unannotated names. The module's x
 * and the function's x deliberately have different types. */
static ZyType annotation(const void *context, const ZyAstNode *owner, const char *name)
{
    if (!strcmp(name, "x")) return owner == context ? ZY_TYPE_WHOLE : ZY_TYPE_REAL;
    if (!strcmp(name, "price")) return ZY_TYPE_REAL;
    if (!strcmp(name, "byte")) return ZY_TYPE_OCTET;
    if (!strcmp(name, "count")) return ZY_TYPE_WHOLE;
    if (!strcmp(name, "invalid")) return (ZyType)(ZY_TYPE_TASK + 1);
    return ZY_TYPE_DYNAMIC;
}

static ZyBytecode *typed(const char *source, ZyExecError *error)
{
    ZyAstArena *arena = zy_arena_create(zy_default_allocator(), 0);
    assert(arena);
    const ZyAstNode *root = zy_parse_source(arena, source, strlen(source), error);
    assert(root);
    ZyBytecode *m = zy_compile_typed_ast(root, source, strlen(source), annotation, root, error);
    zy_arena_destroy(arena);
    return m;
}

static void type_failure(const char *source, const char *message)
{
    ZyExecError error = {0};
    ZyBytecode *m = typed(source, &error);
    FILE *file = tmpfile();
    assert(m && file);
    assert(!zy_vm_run(m, file, NULL, NULL, &error));
    assert(strstr(error.message, message) && ftell(file) == 0);
    fclose(file);
    zy_bytecode_free(m);
}

static void check_types(void)
{
    ZyExecError error = {0};
    ZyBytecode *m = typed("x = 5\nprice = x\nbyte = 5\n"
                          "func f(x, count):\n    give x\n"
                          "show(x, price, byte, f(x, 1))\n", &error);
    assert(m);
    output(m, "5 5.0 5 5.0\n");
    FILE *file = tmpfile();
    assert(file && zy_bytecode_write(file, m, &error));
    zy_bytecode_free(m);
    rewind(file);
    m = zy_bytecode_read(file, &error);
    fclose(file);
    assert(m);
    output(m, "5 5.0 5 5.0\n");

    file = tmpfile();
    assert(file && zy_disassemble(file, m, &error));
    rewind(file);
    char listing[2048];
    size_t size = fread(listing, 1, sizeof listing - 1, file);
    listing[size] = '\0';
    assert(strstr(listing, "CHECK_TYPE") && strstr(listing, "3  ; real"));
    assert(strstr(listing, "7  ; octet") && strstr(listing, "octet(5)"));
    fclose(file);
    zy_bytecode_free(m);

    /* An invalid literal fails during compilation. A nonliteral must go
       through the VM, even on a later assignment to the same name. */
    assert(!typed("invalid = 1\n", &error) && strstr(error.message, "invalid type"));
    assert(!typed("x = \"bad\"\n", &error) && strstr(error.message, "TypeError"));
    assert(!typed("byte = 256\n", &error) && strstr(error.message, "OverflowError"));
    assert(!typed("byte = -1\n", &error) && strstr(error.message, "OverflowError"));
    m = typed("byte = 0\nshow(byte)\nbyte = 255\nshow(byte)\n", &error);
    assert(m);
    output(m, "0\n255\n");
    zy_bytecode_free(m);
    type_failure("x = 1\ns = \"bad\"\nx = s\n", "TypeError: expected whole, got text");
    type_failure("byte = 1 + 4\n", "TypeError: expected octet, got whole");
    type_failure("func f(x, count):\n    show(x)\nf(1, false)\n", "TypeError: expected whole");
    /* A declared type, even dynamic, takes priority over the callback. */
    m = typed("x: text = \"ok\"\nprice: dynamic = false\nshow(x, price)\n", &error);
    assert(m);
    output(m, "ok false\n");
    zy_bytecode_free(m);
    assert(strstr(zy_exec_value_message(ZY_VAL_TOO_DEEP), "RecursionError"));
    assert(strstr(zy_exec_value_message(ZY_VAL_UNHASHABLE), "TypeError"));
}

static void source_annotations(void)
{
    /* The parser must pass every annotation through to the operand of
     * CHECK_TYPE, including those whose values require another module. */
    for (unsigned type = ZY_TYPE_DYNAMIC; type <= ZY_TYPE_TASK; type++) {
        char source[128];
        snprintf(source, sizeof source, "func f(x: %s):\n    give x\n",
                 zy_type_name((ZyType)type));
        ZyBytecode *m = compile(source);
        assert(m->chunk_count == 2);
        const ZyChunk *f = &m->chunks[1];
        ZyInstruction ins;
        assert(zy_decode(f, 0, &ins) && ins.op == ZY_BC_LOAD && ins.argument == 0);
        assert(zy_decode(f, ins.next, &ins));
        if (type == ZY_TYPE_DYNAMIC) {
            assert(ins.op == ZY_BC_RETURN);
        } else {
            assert(ins.op == ZY_BC_CHECK_TYPE && ins.argument == type);
            assert(zy_decode(f, ins.next, &ins) && ins.op == ZY_BC_STORE && ins.argument == 0);
        }
        zy_bytecode_free(m);
    }
    example("n: octet = 0\nn = +255\nx: real = 1\nx: real = 2\n"
            "a: dynamic = nil\na = true\nshow(n, x, a)\n", "255 2.0 true\n");
    compile_error("x = false\nx: whole = 1\n", "expected whole, got logic");
    compile_error("x: octet = -1\n", "OverflowError");
    compile_error("blueprint C:\n    n: whole = nil\n", "expected whole, got nil");
    compile_error("func f(x: whole):\n    x: real = 1\n", "conflicting type annotation");
    runtime_error("func f():\n    give 5\nx: octet = f()\n", "expected octet, got whole");
}

static void rune_literals(void)
{
    ZyBytecode *m = compile("show('A', \"A\", 65, 'A')\n");
    assert(m->constant_count == 3 && m->constants[0].tag == ZY_VALUE_RUNE);
    output(m, "A A 65 A\n");
    zy_bytecode_free(m);
    example("show(len(\"a\\0b\"), \"Ж\\n🙂\"[2], '\\0' == '\\0', \"\" == \"\")\n",
            "3 🙂 true true\n");
    compile_error("show(\"\\u0041\")\n", "unknown escape");
    compile_error("show('\\q')\n", "unknown escape");
    compile_error("show('')\n", "expected one character");
    compile_error("show('ab')\n", "expected one character");
    compile_error("x: text = 'Z'\n", "expected text, got rune");
    compile_error("x: rune = \"Z\"\n", "expected rune, got text");

    /* Reuse the parsed span with a malformed scalar, bypassing the lexer. */
    const char original[] = "show('\xe2\x82\xac')\n";
    const char *bad[] = {"show('\xed\xa0\x80')\n", "show('\xe0\x80\x80')\n",
                         "show('\xe2\x82X')\n", "show('abc')\n"};
    ZyExecError error = {0};
    ZyAstArena *arena = zy_arena_create(zy_default_allocator(), 0);
    assert(arena);
    const ZyAstNode *root = zy_parse_source(arena, original, sizeof original - 1, &error);
    assert(root);
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i) {
        assert(!zy_compile_ast(root, bad[i], strlen(bad[i]), &error));
        if (!strcmp(bad[i], "show('abc')\n"))
            assert(error.offset == 5 && strstr(error.message, "invalid rune"));
        else
            assert(error.offset == 6 && strstr(error.message, "invalid UTF-8"));
    }
    zy_arena_destroy(arena);
    /* The decoder reports the first bad byte, even after a valid escape. */
    const char invalid[] = "show(\"a\\n\xff\\q\")\n";
    assert(!zy_compile_source(invalid, sizeof invalid - 1, &error));
    assert(error.offset == 9 && strstr(error.message, "invalid UTF-8"));
}

static void lifetime(void)
{
    char source[] = "func combine(x):\n    give x + \"!\"\n"
                    "show(combine(\"Hi\" + \"!\"), 1, 1.0, 1, \"Hi\")\n";
    ZyExecError error = {0};
    ZyAstArena *arena = zy_arena_create(zy_default_allocator(), 0);
    assert(arena);
    const ZyAstNode *root = zy_parse_source(arena, source, sizeof source - 1, &error);
    assert(root);
    ZyBytecode *m = zy_compile_ast(root, source, sizeof source - 1, &error);
    zy_arena_destroy(arena);
    memset(source, 'x', sizeof source);
    assert(m && m->chunk_count == 2 && m->constant_count == 4);
    assert(!strcmp(m->chunks[1].fn.name, "combine"));
    assert(m->chunks[1].max_stack == 2);
    for (int i = 0; i < 3; i++) {
        assert(zy_gc_collect(m->heap, NULL) && zy_heap_count(m->heap) == 2);
        output(m, "Hi!! 1 1.0 1 Hi\n");
    }
    /* Damage a function after compilation. The VM must validate again
       before it executes the first instruction of the module. */
    m->chunks[1].code[0] = 0xff;
    FILE *file = tmpfile();
    assert(file && !zy_vm_run(m, file, NULL, NULL, &error));
    assert(ftell(file) == 0 && strstr(error.message, "BytecodeError"));
    fclose(file);
    zy_bytecode_free(m);
}

static void iteration(void)
{
    example("show(20 within [10, 20], 3 not within [1, nil], [2] within [[2]])\n"
            "show(2.0 within span(0, 8, 2), 2.5 within span(0, 8))\n",
            "true true true\ntrue false\n");
    example("show([], [1, [2, 3], nil])\n"
            "seal items = [[1]]\nitems[0][0] = 4\nshow(items)\n",
            "[] [1, [2, 3], nil]\n[[4]]\n");
    example("func next(x):\n    give x + 1\nshow(next(2))\n", "3\n");
    example("func f():\n    attempt:\n        emit next(s)\n"
            "    rescue:\n        emit 7\ns = f()\nshow(next(s))\n", "7\n");
    example("func f():\n    emit 1\n    emit 2\ns = f()\n"
            "cycle x within s:\n    show(x)\n    stop\nshow(next(s))\n", "1\n2\n");
    example("func f():\n    emit nil\ns = f()\nshow(next(s))\n"
            "cycle i within span(0, 2):\n    attempt:\n        next(s)\n"
            "    rescue:\n        show(i)\n", "nil\n0\n1\n");
    compile_error("func f():\n    emit 1\n    give 2\n", "give in stream");
    compile_error("async func f():\n    emit 1\n", "emit in async");
    compile_error("next()\n", "expects 1 argument");
    compile_error("iter(1, 2)\n", "expects 1 argument");
    compile_error("span(1)\n", "expects 2 or 3 arguments");
    runtime_error("iter(5)\n", "TypeError");
    runtime_error("show(1 within 2)\n", "TypeError");
    runtime_error("next([])\n", "TypeError");
    runtime_error("next(iter([]))\n", "StopIteration");
    runtime_error("a = [1]\na[1] = 2\n", "IndexError");
    runtime_error("show([][-1])\n", "IndexError");
    runtime_error("show([1][nil])\n", "TypeError");
    runtime_error("span(0, 3, 0)\n", "ValueError");
    runtime_error("func f(x):\n    emit x\nf()\n", "expects 1");
    runtime_error("func f():\n    emit val\n    val = 1\nnext(f())\n", "uninitialized");
    runtime_error("func f():\n    emit next(s)\ns = f()\nnext(s)\n", "cannot resume stream");
    runtime_error("blueprint Meta:\n    func before_create(this, name):\n"
                  "        emit name\nblueprint A(meta=Meta):\n    null\n", "TypeError");

    /* No suspended frame or list may survive its VM after the last root
     * disappears. Repeat on the same module, including a partially read stream. */
    ZyBytecode *m = compile("func items(x):\n    emit [x]\n    emit x\n"
                            "s = items([1])\nshow(next(s))\n");
    assert(zy_gc_collect(m->heap, NULL));
    size_t count = zy_heap_count(m->heap);
    for (size_t i = 0; i < 3; i++) {
        output(m, "[[1]]\n");
        assert(zy_gc_collect(m->heap, NULL) && zy_heap_count(m->heap) == count);
    }
    zy_bytecode_free(m);
}

static void builtins(void)
{
    example("show(len(\"Ж🙂\\0\"), len([]), len(span(5, -2, -2)))\n"
            "show(type(1), type(1.0), type(nil), type(true), type('Z'), type(input))\n"
            "show(whole(\"-3\"), whole(-3.9), real(\"1.25\"), real(2), \"#\" + text(7))\n"
            "show(text(false), text([\"a\", nil]), type(text(1)), type(type(1)))\n",
            "3 0 4\nwhole real nil logic rune callable\n-3 -3 1.25 2.0 #7\n"
            "false [\"a\", nil] text text\n");
    example("func apply(f, x):\n    give f(x)\n"
            "func other(len):\n    give len(3.5)\n"
            "show(apply(whole, \"42\"), apply(len, [1, 2]), other(whole))\n"
            "show(apply(next, apply(iter, [3])), len == len, len == type)\n",
            "42 2 3\n3 true false\n");
    example("func len(x):\n    give x + 10\nshow(len(2))\n", "12\n");
    compile_error("input(1, 2)\n", "expects 0 or 1");
    compile_error("type()\n", "expects 1 argument");
    compile_error("len(1, 2)\n", "expects 1 argument");
    runtime_error("f = input\nf(1, 2)\n", "TypeError");
    runtime_error("len(nil)\n", "TypeError");
    runtime_error("len(span(-9223372036854775808, 9223372036854775807))\n", "OverflowError");
    runtime_error("whole(\"12a\")\n", "ValueError: invalid value for whole");
    runtime_error("whole(\"9223372036854775808\")\n", "OverflowError: value out of range for whole");
    runtime_error("real(\"x\")\n", "ValueError: invalid value for real");
    runtime_error("real([])\n", "TypeError: cannot convert list to real");
}

static void collections(void)
{
    example("show((), (1), (1,), (1, 2,), {}, set(), {3, 2, 3,})\n"
            "p: tuple = (1, 2)\ns: set = {p, p, 5, 5.0}\n"
            "m: map = {\"a\": 1, p: \"pair\", \"a\": 3,}\n"
            "m[\"a\"] += 2\nm[\"b\"] = nil\n"
            "show(m, m[(1, 2)], len(m), len(s), len(p))\n"
            "show(p within s, \"b\" within m, 2 within p, \"a\" not within {})\n"
            "show(type(m), type(p), type(s), {1, 2} == {2, 1}, {1: 2} == {1.0: 2})\n",
            "() 1 (1,) (1, 2) {} set() {3, 2}\n"
            "{\"a\": 5, (1, 2): \"pair\", \"b\": nil} pair 3 2 2\n"
            "true true true true\nmap tuple set true true\n");
    example("a = [0, 1, 2, 3]\nb = a[0:2]\nb[0] = 9\n"
            "show(a, b, a[2:], a[:2], a[3:1], a[::2], a[::-1])\n"
            "show(a[-3:-1], a[-99:99], a[1::-1], a[:-1:-1], a[3:0:-2])\n"
            "show(a[::-9223372036854775808], a[::9223372036854775807], [][::-1])\n"
            "show((1, 2, 3)[1:2], (1, 2)[0], ()[:], (1, 2)[::-1])\n",
            "[0, 1, 2, 3] [9, 1] [2, 3] [0, 1] [] [0, 2] [3, 2, 1, 0]\n"
            "[1, 2] [0, 1, 2, 3] [1, 0] [] [3, 1]\n[3] [0] []\n(2,) 1 () (2, 1)\n");
    example("s = \"Ж🙂wЁ\"\nshow(s[1], s[0:2], s[::-1], s[1::2], s[2:2] == \"\")\n"
            "show(\"🙂w\" within s, \"a\" within \"\\0a\", \"\" within \"\")\n",
            "🙂 Ж🙂 Ёw🙂Ж 🙂Ё true\ntrue true true\n");
    example("func mark(x):\n    show(x)\n    give x\n"
            "m = {mark(1): mark(2), mark(3): mark(4)}\n"
            "m[mark(1)] += mark(10)\nshow(m)\n"
            "show([0, 1, 2][mark(0):mark(2):mark(1)])\n",
            "1\n2\n3\n4\n1\n10\n{1: 12, 3: 4}\n0\n2\n1\n[0, 1]\n");
    example("func f():\n    emit \"a\" + \"b\"\n    emit \"ab\"\n    emit nil\n"
            "show(set(f()), set([1, 1, 2]), set((2, 3)), set({\"a\": 5}))\n"
            "cycle k within {\"a\": 1, \"b\": 2}:\n    show(k)\n"
            "cycle t within {(3,), (4,), (4,)}:\n    show(t[0])\n",
            "{\"ab\", nil} {1, 2} {2, 3} {\"a\"}\na\nb\n3\n4\n");
    compile_error("a = {1: 2, 3}\n", "SyntaxError");
    compile_error("a = {1, 2: 3}\n", "SyntaxError");
    compile_error("a = (1,,)\n", "SyntaxError");
    compile_error("a = [1][1:2:3:4]\n", "SyntaxError");
    compile_error("a = [1][missing:]\n", "unknown name");
    compile_error("a = {1: missing}\n", "unknown name");
    compile_error("a: tuple = {1, 2}\n", "expected tuple, got set");
    runtime_error("show({}[\"missing\"])\n", "KeyError");
    runtime_error("show({[]: 1})\n", "unhashable");
    runtime_error("show({(1, [])})\n", "unhashable");
    runtime_error("show([] within {})\n", "unhashable");
    runtime_error("a = (1, 2)\na[0] = 3\n", "immutable");
    runtime_error("show((1,)[1])\n", "IndexError");
    runtime_error("show({1, 2}[0])\n", "TypeError");
    runtime_error("show([1][::0])\n", "ValueError");
    runtime_error("show({}[:])\n", "TypeError");
    runtime_error("show([1][1.0:2])\n", "TypeError");
}

static void collection_methods(void)
{
    example("xs = []\nys = xs\nshow(xs.append(2), xs.insert(0, 1), xs.insert(2, 3))\n"
            "show(ys, ys.len() == len(xs))\nshow(xs.remove(1), ys)\n"
            "m = {}\nshow(m.set(\"a\", nil), m.get(\"a\"), m.has(\"a\"))\n"
            "show(m.get(\"b\"), m.has(\"b\"))\n"
            "m.set(\"a\", 2)\nm.set((1, 2), 7)\nshow(m.get((1, 2)), m[\"a\"], m.len())\n"
            "show(m.remove(\"a\"), m.has(\"a\"))\n"
            "s = set()\nshow(s.add(1), s.add(1.0), s.has(1), s.len())\n"
            "show(s.remove(1.0), s.len(), s.has(1))\n",
            "nil nil nil\n[1, 2, 3] true\nnil [1, 3]\nnil nil true\nnil false\n7 2 2\n"
            "nil false\nnil nil true 1\nnil 0 false\n");
    /* A native callable in a class field must not be rebound to the instance. */
    example("xs = []\nblueprint Box:\n    save = xs.append\n"
            "    func append(this, x):\n        give x + 1\n"
            "box = Box()\nbox.save(box.append(4))\nshow(xs)\n"
            "func apply(f, x):\n    give f(x)\n"
            "m = {\"a\": 42}\nget = m.get\nm = {}\nshow(apply(get, \"a\"))\n",
            "[5]\n42\n");
    example("m = {\"a\": 1, \"b\": 2}\ncycle k within m:\n    m.set(k, m[k] + 1)\n"
            "s = {1, 2}\ncycle k within s:\n    s.add(k)\nshow(m, s)\n",
            "{\"a\": 2, \"b\": 3} {1, 2}\n");
    runtime_error("[].append()\n", "arguments to list.append");
    runtime_error("[].insert(1, 3)\n", "IndexError");
    runtime_error("[].insert(true, 3)\n", "index must be whole");
    runtime_error("[1].remove(-1)\n", "IndexError");
    runtime_error("[1].remove(1)\n", "IndexError");
    runtime_error("[1].len(1)\n", "arguments to list.len");
    runtime_error("{}.set(1)\n", "arguments to map.set");
    runtime_error("{}.get([])\n", "unhashable");
    runtime_error("{}.set([], 1)\n", "unhashable");
    runtime_error("{}.has(set())\n", "unhashable");
    runtime_error("{}.remove(0)\n", "KeyError");
    runtime_error("set().add({})\n", "unhashable");
    runtime_error("set().has([])\n", "unhashable");
    runtime_error("set().remove(0)\n", "KeyError");
    runtime_error("[].add(1)\n", "AttributeError");
    runtime_error("{}.append(1)\n", "AttributeError");
    runtime_error("s = set()\ns.len = 1\n", "AttributeError");
    runtime_error("xs = [1]\ncycle x within xs:\n    xs.append(x)\n", "RuntimeError");
    runtime_error("m = {1: 2}\ncycle k within m:\n    m.remove(k)\n", "RuntimeError");
    runtime_error("s = {1}\ncycle x within s:\n    s.add(2)\n", "RuntimeError");
}

static void vectors(void)
{
    example("scores: vector[whole] = [90, 85, 100]\na = scores\na[1] += 1\n"
            "b = a[::-1]\nb[0] = 7\n"
            "show(type(a), len(a), a, 86 within scores, type(b), b[0])\n"
            "func first(a: vector[whole]):\n    give a[0]\n"
            "v: vector = scores\nshow(first(v))\nscores = [9, 8]\n"
            "cycle i within scores:\n    show(i)\n",
            "vector 3 [90, 86, 100] true vector 7\n90\n9\n8\n");
    example("r: vector[real] = [2, 4.5]\nr[1] = 3\n"
            "seal q: vector[octet] = [0, 1]\nq[1] = +255\n"
            "show(type(r[0]), r[1], type(q[1]), q[1])\n"
            "blueprint Student:\n    marks: vector[text] = [\"да\"]\n"
            "show(Student().marks[0], type([1]), type([]))\n",
            "real 3.0 octet 255\nда list list\n");
    example("v: vector[whole] = [7]\na = v\nattempt:\n    a[0] = false\n"
            "rescue:\n    show(v[0])\n", "7\n");
    compile_error("v: vector[whole] = [1, \"x\"]\n", "expected whole, got text");
    compile_error("v: vector[octet] = [256]\n", "OverflowError");
    compile_error("v: vector[octet] = [1]\nv[0] = 256\n", "OverflowError");
    compile_error("v: vector[whole] = [1]\nv[0] = \"x\"\n", "expected whole, got text");
    compile_error("v: vector[text] = [\"a\"]\nn: whole = v[0]\n", "expected whole, got text");
    compile_error("v: vector[whole] = []\nv: vector[text] = []\n", "conflicting type annotation");
    compile_error("v: vector[dynamic] = []\n", "concrete element type");
    compile_error("v: list[whole] = []\n", "expected vector[T]");
    compile_error("v: vector[] = []\n", "SyntaxError");
    compile_error("v: vector[whole, real] = []\n", "SyntaxError");
    runtime_error("func f():\n    give \"x\"\nv: vector[whole] = [1, f()]\n",
                  "vector element 1: expected whole, got text");
    runtime_error("func f(a: vector[whole]):\n    give a\nv: vector[text] = []\nf(v[:])\n",
                  "expected vector[whole], got vector[text]");
    runtime_error("func f(a: vector[whole]):\n    give a\nf([1])\n", "got list");
    runtime_error("v: vector[whole] = []\nshow(v[0])\n", "IndexError");
    runtime_error("v: vector[whole] = [1]\nv[1] = 2\n", "IndexError");
    runtime_error("v: vector[whole] = [1]\nshow({v: 2})\n", "unhashable");
}

int main(void)
{
    builtins();
    collections();
    collection_methods();
    vectors();
    example("", "");
    example("x = 10 + 20\nshow(x)\nseal limit = 40\nx = limit - x\nshow(x)\n", "30\n10\n");
    example("show(2 + 3 * 4, (2 + 3) * 4, 2 ** 3 ** 2, -7 // 3, -7 % 3, 7 / 2)\n",
            "14 20 512 -3 2 3.5\n");
    example("show(5 & 3, 5 | 3, 5 ^ 3, ~5, 5 shl 1, 5 shr 1)\n", "1 7 6 -6 10 2\n");
    example("show(-9223372036854775808, 1e2, +2, nil, not true, 2 != 3)\n",
            "-9223372036854775808 100.0 2 nil false true\n");
    example("show(-09223372036854775808)\n", "-9223372036854775808\n");
    /* Rounding the operands first loses the low bit in both examples. */
    example("show(9007199254740993 / 3 == 3002399751580331, (-1) ** -9007199254740993)\n",
            "true -1.0\n");
    example("show(\"Привет, \" + \"ZYRON!\", \"a\\tb\\n\\\"c\\\"\")\n",
            "Привет, ZYRON! a\tb\n\"c\"\n");
    example("show(false and 1 / 0, true or 1 / 0, 0 ?? 1 / 0, nil ?? 42)\n"
            "show(1 and 10, 0 or 20, false ?? 5)\n", "false true 0 42\n10 20 false\n");
    example("func factorial(n):\n    when n <= 1:\n        give 1\n"
            "    give n * factorial(n - 1)\nshow(factorial(5))\n", "120\n");
    example("x = 3\nfunc f(x):\n    local = x + 1\n    give local\n"
            "func g(callable):\n    give callable(x)\nshow(g(f), x)\n", "4 3\n");
    example("func noop():\n    null\nprint_line = show\nprint_line(noop())\n", "nil\n");
    example("score = 80\nwhen score >= 90:\n    show(1)\nmaybe score >= 70:\n"
            "    show(2)\nmaybe score >= 60:\n    show(3)\nelse:\n    show(4)\n", "2\n");
    example("i = 0\nuntil i >= 5:\n    i = i + 1\n    when i == 2:\n        skip\n"
            "    when i == 4:\n        stop\n    show(i)\nshow(i)\n", "1\n3\n4\n");
    example("until true:\n    show(0)\nwhen false:\n    show(0)\nelse:\n    show(1)\n", "1\n");
    example("func sum(n):\n    when n == 0:\n        give 0\n"
            "    give n + sum(n - 1)\nshow(sum(150))\n", "11325\n");
    lifetime();
    iteration();
    check_types();
    source_annotations();
    rune_literals();

    compile_error("show(unknown)\n", "NameError");
    compile_error("seal x = 1\nx = 2\n", "sealed");
    compile_error("func f(x, x):\n    give x\n", "duplicate parameter");
    compile_error("give 42\n", "outside function");
    compile_error("stop\n", "outside loop");
    compile_error("skip\n", "outside loop");
    compile_error("emit 1\n", "outside function");
    compile_error("blueprint User(meta=Unknown):\n    null\n", "NameError");
    compile_error("blueprint Meta:\n    null\nblueprint X(meta=Meta, meta=Meta):\n    null\n",
                  "SyntaxError");
    compile_error("blueprint A:\n    null\nblueprint B(A, A):\n    null\n", "one base");
    compile_error("func f():\n    attempt:\n        null\n    ensure:\n        give 1\n",
                  "cannot leave ensure");
    compile_error("attempt:\n    null\nshow(1)\n", "expected rescue or ensure");
    compile_error("func f():\n    give await 1\n", "await outside async");
    compile_error("async x = 1\n", "expected func after async");
    compile_error("cancel()\n", "expects 1 argument");
    runtime_error("cancel(42)\n", "TypeError");
    runtime_error("async func f(x):\n    give x\nawait f()\n", "expects 1");
    runtime_error("blueprint Meta:\n    async func before_create(this, name):\n"
                  "        show(name)\nblueprint A(meta=Meta):\n    null\n", "TypeError");
    example("func cancel(x):\n    give x + 1\nshow(cancel(1))\n", "2\n");
    compile_error("show(\"\\q\")\n", "unknown escape");
    compile_error("show(9223372036854775808)\n", "out of range");
    compile_error("show(1 + )\n", "SyntaxError");
    compile_error("show(\"oops)\n", "LexicalError");
    example("func outer(a):\n    func inner():\n        give a\n    give inner\n"
            "show(outer(42)(), outer(nil)())\n", "42 nil\n");
    example("func build():\n    func fact(n):\n        when n == 0:\n            give 1\n"
            "        give n * fact(n - 1)\n    give fact\nshow(build()(5))\n", "120\n");
    example("func outer():\n    x = 1\n    func left():\n        give x\n"
            "    func right():\n        give x\n    x = 2\n    show(left(), right(), x)\n"
            "    func shadow():\n        x = 3\n        give x\n    show(shadow(), x)\n"
            "outer()\n", "2 2 2\n3 2\n");
    runtime_error("func outer():\n    func read():\n        give x\n    give read\n"
                  "    x = nil\nshow(outer()())\n", "uninitialized");
    runtime_error("show(x)\nx = nil\n", "uninitialized");
    runtime_error("func f(a):\n    give a\nf()\n", "expects 1");
    runtime_error("x = 42\nx()\n", "not callable");
    runtime_error("x = 42\nshow(x.square)\n", "TypeError");
    runtime_error("show(9223372036854775807 + 1)\n", "OverflowError");
    runtime_error("show(1 / 0)\n", "ZeroDivisionError");
    runtime_error("show(1 shl 64)\n", "shift outside");
    runtime_error("show(1 + \"1\")\n", "TypeError");
    runtime_error("func f():\n    give f()\nf()\n", "RecursionError");
    runtime_error("use demo\n", "ImportError");
    return 0;
}
