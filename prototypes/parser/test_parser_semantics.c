#include "descent.h"
#include "zyron/semantic.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void check(const char *text, ZySemanticStatus expected)
{
    ZyAstArena *arena = zy_arena_create(zy_default_allocator(), 0);
    assert(arena);
    ZySource source = {text, strlen(text), 1};
    ZyParseResult parsed = zy_parse_program(source, arena);
    assert(parsed.root && !parsed.error);
    ZySemantic semantic;
    assert(zy_semantic_analyze(&semantic, parsed.root, text, source.length) == expected);
    zy_semantic_free(&semantic);
    zy_arena_destroy(arena);
}

int main(void)
{
    check("blueprint B:\n    func f(this):\n        give this\n", ZY_SEMANTIC_OK);
    check("blueprint B:\n    func f():\n        null\n", ZY_SEMANTIC_METHOD_THIS);
    check("blueprint B:\n    func f(x, this):\n        null\n", ZY_SEMANTIC_METHOD_THIS);
    check("func f(this):\n    give this\n", ZY_SEMANTIC_OK);
    check("async func load(f, x):\n    give await f() + x\n", ZY_SEMANTIC_OK);
    check("async func load():\n    give await missing()\n", ZY_SEMANTIC_UNKNOWN_NAME);
    check("show(this)\n", ZY_SEMANTIC_UNKNOWN_NAME);
    check("x = 0\nx += 1\n", ZY_SEMANTIC_OK);
    check("seal x = 0\nx += 1\n", ZY_SEMANTIC_SEALED_REASSIGNED);
    check("attempt:\n    trigger \"x\"\nrescue:\n    show(1)\nensure:\n    show(2)\n",
          ZY_SEMANTIC_OK);
    check("func f():\n    attempt:\n        null\n    ensure:\n        give 1\n",
          ZY_SEMANTIC_LEAVES_ENSURE);
    puts("Parser + Semantic regressions passed");
}
