#undef NDEBUG /* keep assert active in Release builds */
/* Source text -> Firuz's lexer -> Zaynab's parser -> the analyzer.
 * Needs include/lexer and src/lexer from feature/collections and
 * prototypes/parser from feature/iteration, so it is not in the common build. */
#include "descent.h"
#include "memory/arena.h"
#include "zyron/semantic.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static ZyAstArena *arena;
static ZySemantic semantic;

static ZySemanticStatus analyze(const char *text)
{
    size_t length = text == NULL ? 0 : strlen(text);
    arena = zy_arena_create(zy_default_allocator(), 0);
    assert(arena != NULL);
    ZyParseResult parsed = zy_parse_program((ZySource){text, length, 7}, arena);
    assert(parsed.error == NULL && parsed.root != NULL);
    return zy_semantic_analyze(&semantic, parsed.root, text, length);
}

static void finish(void)
{
    zy_semantic_free(&semantic);
    zy_arena_destroy(arena);
}

static void expect_ok(const char *text)
{
    assert(analyze(text) == ZY_SEMANTIC_OK);
    finish();
}

/* The reported place must be exactly the given piece of the source. */
static void expect_error(const char *text, ZySemanticStatus status, const char *place)
{
    assert(analyze(text) == status);
    ZySourceSpan at = semantic.error;
    assert(at.file_id == 7 && at.end - at.begin == strlen(place));
    assert(memcmp(text + at.begin, place, strlen(place)) == 0);
    finish();
}

static void test_spec_programs(void)
{
    expect_ok(NULL);
    expect_ok("");
    expect_ok(">> only a comment\n");
    /* LANGUAGE_SPEC.md 2.1, 7.1, 7.4, 8.1 */
    expect_ok("x = 10\ny = 20\n\nwhen x < y:\n    show(x)\n    show(y)\n\nshow(\"End\")\n");
    expect_ok("score = 80\n\nwhen score >= 90:\n    show(\"Excellent\")\n"
              "maybe score >= 70:\n    show(\"Good\")\nelse:\n    show(\"Try again\")\n");
    expect_ok("cycle i within span(0, 6):\n    when i == 2:\n        skip\n"
              "    when i == 4:\n        stop\n    show(i)\n");
    expect_ok("func factorial(n):\n    when n <= 1:\n        give 1\n"
              "    give n * factorial(n - 1)\n\nshow(factorial(5))  >> 120\n");
    /* 8.3, 12.2 */
    expect_ok("func decorate(f):\n    func wrapped():\n        show(\"Before\")\n"
              "        give f()\n    give wrapped\n\nfunc greet():\n    show(\"Hello\")\n\n"
              "wrapped = decorate(greet)\nwrapped()\n");
    expect_ok("use math_utils\n\nshow(math_utils.square(5))\n");
}

static void test_functions(void)
{
    /* 8.2: factor is captured, x is a parameter. */
    assert(analyze("func make_multiplier(factor):\n    func multiply(x):\n"
                   "        give factor * x\n    give multiply\n\n"
                   "double = make_multiplier(2)\nshow(double(5))\n") == ZY_SEMANTIC_OK);
    assert(semantic.count == 3);
    assert(semantic.functions[1].scope->symbols[0].captured);
    assert(semantic.functions[2].arity == 1);
    assert(semantic.functions[2].scope->capture_count == 1);
    finish();

    /* 10.3 */
    assert(analyze("func example():\n    show(\"Started\")\n    emit 10\n    emit 20\n\n"
                   "g = example()\nshow(next(g))\n") == ZY_SEMANTIC_OK);
    assert(semantic.functions[1].is_stream && !semantic.functions[0].is_stream);
    finish();
}

static void test_blueprints(void)
{
    /* 11: bases in brackets are optional. */
    assert(analyze("blueprint Animal:\n    func speak(this):\n        show(\"Animal\")\n\n"
                   "blueprint Dog(Animal):\n    func speak(this):\n        show(this.name)\n\n"
                   "dog = Dog()\ndog.speak()\n") == ZY_SEMANTIC_OK);
    assert(semantic.count == 3 && semantic.functions[1].arity == 1);
    finish();
    expect_ok("blueprint Dog:\n    legs = 4\n    func count(this):\n        give this.legs\n");
    expect_error("blueprint Dog:\n    func speak():\n        null\n",
                 ZY_SEMANTIC_METHOD_THIS, "speak");
    expect_error("show(this)\n", ZY_SEMANTIC_UNKNOWN_NAME, "this");
}

/* The nodes the parser has supported since c6c5b01. */
static void test_new_nodes(void)
{
    /* 12.1 */
    expect_ok("func divide(a, b):\n    when b == 0:\n        trigger \"Division by zero\"\n"
              "    give a / b\n\nattempt:\n    show(divide(10, 0))\nrescue:\n"
              "    show(\"Error\")\nensure:\n    show(\"Finished\")\n");
    expect_ok("func f():\n    attempt:\n        null\n    ensure:\n"
              "        cycle i within [1, 2]:\n            stop\n");
    expect_error("func f():\n    attempt:\n        null\n    ensure:\n        give 1\n",
                 ZY_SEMANTIC_LEAVES_ENSURE, "give 1");
    expect_error("trigger abc\n", ZY_SEMANTIC_UNKNOWN_NAME, "abc");

    expect_error("a = [1, [abc]]\n", ZY_SEMANTIC_UNKNOWN_NAME, "abc");
    /* Changing an element is not a new binding, += on the name is. */
    expect_ok("seal a = [1]\na[0] += 1\na.b += 1\n");
    expect_error("a = [1]\na[0] += abc\n", ZY_SEMANTIC_UNKNOWN_NAME, "abc");
    expect_error("a[0] += 1\n", ZY_SEMANTIC_UNKNOWN_NAME, "a");
    expect_error("seal a = 1\na += 1\n", ZY_SEMANTIC_SEALED_REASSIGNED, "a");

    expect_ok("blueprint M:\n    null\nblueprint A(meta=M):\n    null\n");
    expect_error("blueprint A(meta=M):\n    null\n", ZY_SEMANTIC_UNKNOWN_NAME, "M");
}

/* Annotations and await, parsed since 8fa45c5. */
static void test_annotations(void)
{
    expect_ok("x: real = 1\nseal s: text = \"a\"\nfunc f(a: whole, b):\n    c: list = [a, b]\n");
    expect_error("x: whole = \"abc\"\n", ZY_SEMANTIC_TYPE_MISMATCH, "\"abc\"");
    expect_error("x: int = 1\n", ZY_SEMANTIC_UNKNOWN_TYPE, "int");
    expect_error("x: octet = 256\n", ZY_SEMANTIC_OCTET_RANGE, "256");
    expect_ok("scores: vector[whole] = [90, 85, 100]\nshow(scores[1])\n");
    expect_ok("func f(x: vector[real]):\n    x = [1, 2.5]\n    give x[1]\n");
    expect_error("v: vector[missing] = []\n", ZY_SEMANTIC_UNKNOWN_TYPE, "missing");
    expect_error("v: list[text] = []\n", ZY_SEMANTIC_TYPE_ARGUMENT, "list");
    expect_error("v: vector[dynamic] = []\n", ZY_SEMANTIC_TYPE_ARGUMENT, "dynamic");
    expect_error("v: vector[whole] = [1, true]\n", ZY_SEMANTIC_TYPE_MISMATCH, "true");
    expect_error("v: vector[octet] = [1, 256]\n", ZY_SEMANTIC_OCTET_RANGE, "256");
    expect_error("v: vector[real] = []\nv: vector[text] = []\n", ZY_SEMANTIC_TYPE_CONFLICT, "text");

    /* await binds before +, its result is known only at run time. */
    expect_ok("attempt:\n    x: text = await 1\nrescue:\n    show(\"caught\")\n");
    expect_ok("x: text = await 1 + 2\n");
    expect_ok("x: text = await -1\n");
    expect_ok("async func f():\n    give \"a\"\nx: text = await f()\n");
    expect_error("x: text = await 1 == 2\n", ZY_SEMANTIC_TYPE_MISMATCH, "await 1 == 2");
}

static void test_errors(void)
{
    expect_error("x = 1\nshow(x + abc)\n", ZY_SEMANTIC_UNKNOWN_NAME, "abc");
    expect_error("func f(a, a):\n    give a\n", ZY_SEMANTIC_DUPLICATE_PARAM, "a");
    expect_error("give 5\n", ZY_SEMANTIC_GIVE_OUTSIDE_FUNC, "give 5");
    expect_error("emit 5\n", ZY_SEMANTIC_EMIT_OUTSIDE_FUNC, "emit 5");
    expect_error("func f():\n    emit 1\n    give 2\n", ZY_SEMANTIC_GIVE_IN_STREAM,
                 "give 2");
    expect_error("stop\n", ZY_SEMANTIC_STOP_OUTSIDE_CYCLE, "stop");
    expect_error("skip\n", ZY_SEMANTIC_SKIP_OUTSIDE_CYCLE, "skip");
    /* 4.3; bytes, not letters, are counted before the place. */
    expect_error("seal PI = 3.14159\ns = \"\xd1\x91\xd0\xb6\"\nPI = 10\n",
                 ZY_SEMANTIC_SEALED_REASSIGNED, "PI");
    expect_error("x = 1\r\nseal x = 2\r\n", ZY_SEMANTIC_SEAL_DECLARED, "x");
    expect_error("blueprint Dog:\n    seal legs = 4\n", ZY_SEMANTIC_BLUEPRINT_BODY,
                 "seal legs = 4");
}

int main(void)
{
    test_spec_programs();
    test_functions();
    test_blueprints();
    test_new_nodes();
    test_annotations();
    test_errors();
    puts("parser + semantic: 6 tests passed");
    return 0;
}
