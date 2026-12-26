#include "descent.h"
#include "lexer/lexer.h"
#include "support/check.h"
#include "zyron/semantic.h"
#include "zyron/source_span.h"

#include <stdbool.h>
#include <string.h>

typedef struct {
    const char *source;
    ZySemanticStatus expected;
    const char *location;
    bool stream;
} ZyExample;

static bool zy_analyze_example(ZyAstArena *arena, const ZyExample *example) {
    ZySource source = {example->source, strlen(example->source), 17};
    ZyParseResult parsed = zy_parse_program(source, arena);
    if (!parsed.root) {
        ZY_CHECK(parsed.error && !strcmp(parsed.error, "out of memory"));
        return false;
    }
    ZY_CHECK(!parsed.error);
    const ZyAstNode *module = parsed.root;

    size_t before = zy_test_live_blocks();
    ZySemantic semantic;
    ZySemanticStatus status = zy_semantic_analyze(&semantic, module, source.bytes, source.length);
    if (status != ZY_SEMANTIC_NO_MEMORY) {
        ZY_CHECK(status == example->expected);
        if (status == ZY_SEMANTIC_OK) {
            ZY_CHECK(semantic.count == 2 && semantic.functions[1].is_stream == example->stream);
        } else {
            const char *at = strstr(source.bytes, example->location);
            ZY_CHECK(at);
            if (status == ZY_SEMANTIC_DUPLICATE_PARAM || status == ZY_SEMANTIC_SEAL_DECLARED) {
                at = strstr(at + 1, example->location);
                ZY_CHECK(at);
            }
            ZY_CHECK(semantic.error.file_id == source.file_id);
            ZY_CHECK(semantic.error.begin == (size_t)(at - source.bytes));
            ZY_CHECK(semantic.error.end == semantic.error.begin + strlen(example->location));
        }
    }
    zy_semantic_free(&semantic);
    ZY_CHECK(zy_test_live_blocks() == before);
    ZY_CHECK(zy_ast_view(module)->kind == ZY_AST_MODULE);
    return status != ZY_SEMANTIC_NO_MEMORY;
}

/* The parser owns the token stream, the arena owns the AST, and each
 * symbol table must keep its own copy of a declared name after reset. */
static void zy_test_seal(ZyAstArena *arena) {
    const char text[] = "x = 1\nseal x = 2\n";
    ZyParseResult parsed = zy_parse_program((ZySource){text, sizeof(text) - 1, 17}, arena);
    ZY_CHECK(parsed.root && !parsed.error);
    const ZyAstSpec *module = zy_ast_view(parsed.root);
    ZY_CHECK(module->kind == ZY_AST_MODULE && module->as.children.count == 2);
    const ZyAstSpec *assignment = zy_ast_view(module->as.children.items[1]);
    ZY_CHECK(assignment->kind == ZY_AST_ASSIGN && assignment->as.assign.is_sealed);
    ZySourceSpan span = assignment->span;
    ZY_CHECK(span.file_id == 17 && span.begin == 6 && span.end == sizeof(text) - 2);
    ZY_CHECK(!memcmp(text + span.begin, "seal x = 2", span.end - span.begin));
    ZySourceSpan target = zy_ast_view(assignment->as.assign.target)->span;
    ZY_CHECK(target.file_id == 17 && target.begin == 11 && target.end == 12);
    char *name = zy_arena_alloc(arena, 2);
    ZY_CHECK(name);
    name[0] = text[target.begin];
    name[1] = '\0';
    ZyScope *outer = zy_scope_new(NULL);
    ZY_CHECK(outer && zy_scope_declare(outer, name) == 0);
    size_t before = zy_test_live_blocks();
    ZY_CHECK(zy_scope_declare_sealed(outer, name) == ZY_SCOPE_SEALED);
    ZY_CHECK(zy_test_live_blocks() == before && outer->count == 1 && !outer->symbols[0].sealed);
    ZyScope *inner = zy_scope_new(outer);
    ZY_CHECK(inner && zy_scope_declare_sealed(inner, name) == 0);
    name[0] = 'y';
    zy_arena_reset(arena);
    ZY_CHECK(zy_scope_declare(outer, "x") == 0);
    ZY_CHECK(zy_scope_declare(inner, "x") == ZY_SCOPE_SEALED);
    zy_scope_free(inner);
    zy_scope_free(outer);
}

/* Syntax errors leave a partial tree. Reuse the real arena after every
 * failure, including errors after a base or metaclass node was created. */
static void zy_invalid_blueprints(ZyAstArena *arena) {
    const char *invalid[] = {
        "blueprint User(meta=Meta, Base):\n    null\n",
        "blueprint User(meta=Meta, meta=Other):\n    null\n",
        "blueprint User(Base, metaclass=Meta):\n    null\n",
        "blueprint User(Base, meta=):\n    null\n",
        "blueprint User(Base, Other):\n    null\n",
    };
    size_t before = zy_test_live_blocks();
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        ZySource source = {invalid[i], strlen(invalid[i]), 17};
        ZyParseResult result = zy_parse_program(source, arena);
        ZY_CHECK(!result.root && result.error && strcmp(result.error, "out of memory"));
        zy_arena_reset(arena);
        ZY_CHECK(zy_test_live_blocks() == before);
    }
}

int main(void) {
    zy_test_start();
    const ZyExample examples[] = {
        {"x = 1\nseal x = 2\n", ZY_SEMANTIC_SEAL_DECLARED, "x", false},
        {"func f(x):\n    emit x\n    give 2\n", ZY_SEMANTIC_GIVE_IN_STREAM, "give 2", false},
        {"func f(x):\n    give x\n    emit 1\n", ZY_SEMANTIC_GIVE_IN_STREAM, "give x", false},
        {"func f(x):\n    emit missing\n", ZY_SEMANTIC_UNKNOWN_NAME, "missing", false},
        {"func f(x, x):\n    give x\n", ZY_SEMANTIC_DUPLICATE_PARAM, "x", false},
        {"func f(x, y):\n    emit x\n    emit y\n", ZY_SEMANTIC_OK, NULL, true},
        {"func f(x):\n    give x\n", ZY_SEMANTIC_OK, NULL, false},
#ifndef ZY_MEMORY_PR2_COMPAT
        {"func f(x: text):\n    y: list = [x]\n    give y\n", ZY_SEMANTIC_OK, NULL, false},
        {"func f(x: int):\n    give x\n", ZY_SEMANTIC_UNKNOWN_TYPE, "int", false},
        {"x: whole = 1\nx: text = \"a\"\n", ZY_SEMANTIC_TYPE_CONFLICT, "text", false},
        {"blueprint A:\n    legs: whole = \"a\"\n", ZY_SEMANTIC_TYPE_MISMATCH, "\"a\"", false},
        {"a: octet = 256\n", ZY_SEMANTIC_OCTET_RANGE, "256", false},
        /* await is dynamic. The runtime, not the analyzer, rejects a non-task. */
        {"async func f():\n    x: text = await 1\n", ZY_SEMANTIC_OK, NULL, false},
        /* Source spans count bytes, including the two bytes of U+04B7. */
        {"x: rune = '\xD2\xB7'\ny: rune = \"z\"\n", ZY_SEMANTIC_TYPE_MISMATCH, "\"z\"", false},
#endif
    };
    /* Small blocks exercise partial construction and reuse after each failure. */
    ZyAstArena *arena = zy_arena_create(zy_default_allocator(), 128);
    ZY_CHECK(arena);
    size_t baseline = zy_test_live_blocks();
    ZY_CHECK(baseline > 0); /* Detect a build without working allocation wrappers. */
    zy_test_seal(arena);
    ZY_CHECK(zy_test_live_blocks() == baseline);
    zy_invalid_blueprints(arena);
    size_t failures = 0;
    for (size_t i = 0; i < sizeof(examples) / sizeof(examples[0]); ++i) {
        for (size_t allowed = 0; ; ++allowed) {
            ZY_CHECK(allowed < 128);
            zy_test_fail_after(allowed);
            bool finished = zy_analyze_example(arena, &examples[i]);
            zy_test_fail_never();
            zy_arena_reset(arena);
            ZY_CHECK(zy_test_live_blocks() == baseline);
            if (finished) {
                ZY_CHECK(allowed > 0);
                break;
            }
            ++failures;
        }
    }
    zy_arena_destroy(arena);
    ZY_CHECK(zy_test_live_blocks() == 0);
    printf("semantic memory: %zu programs, seal scope, %zu allocation failures, zero live blocks\n",
           sizeof(examples) / sizeof(examples[0]), failures);
    return 0;
}
