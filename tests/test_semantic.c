#undef NDEBUG /* keep assert active in Release builds */
#include "memory/arena.h"
#include "zyron/semantic.h"

#include <assert.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A tiny parser for these tests only: names, numbers, +, calls and the
 * statements the AST has. Replace it with Zaynab's parser when it lands. */
static ZyAstArena *arena;
static const char *src;
static size_t pos;

static ZySpan since(size_t begin)
{
    return (ZySpan){.begin = begin, .end = pos};
}

static const ZyAstNode *make(ZyAstSpec spec)
{
    const ZyAstNode *node = NULL;
    assert(zy_ast_make(arena, &spec, &node) == ZY_AST_OK);
    return node;
}

static bool take(char c)
{
    while (src[pos] == ' ') {
        pos++;
    }
    if (src[pos] != c) {
        return false;
    }
    pos++;
    return true;
}

static ZySpan word(void)
{
    while (src[pos] == ' ') {
        pos++;
    }
    size_t begin = pos;
    while (isalnum((unsigned char)src[pos]) || src[pos] == '_') {
        pos++;
    }
    assert(pos > begin);
    return since(begin);
}

static bool is(ZySpan span, const char *text)
{
    size_t size = strlen(text);
    return span.end - span.begin == size &&
           memcmp(src + span.begin, text, size) == 0;
}

static const ZyAstNode *expression(void);

static const ZyAstNode *operand(ZySpan first)
{
    bool number = isdigit((unsigned char)src[first.begin]);
    const ZyAstNode *node = make((ZyAstSpec){
        .kind = number ? ZY_AST_LITERAL : ZY_AST_NAME, .span = first});
    while (src[pos] == '(') {
        const ZyAstNode *args[8];
        size_t count = 0;
        pos++;
        while (!take(')')) {
            assert(count < 8);
            args[count++] = expression();
            take(',');
        }
        node = make((ZyAstSpec){.kind = ZY_AST_CALL,
                                .span = since(first.begin),
                                .as.call = {node, {args, count}}});
    }
    return node;
}

static const ZyAstNode *expression_from(ZySpan first)
{
    const ZyAstNode *left = operand(first);
    while (take('+')) {
        ZySpan op = since(pos - 1);
        const ZyAstNode *right = operand(word());
        left = make((ZyAstSpec){
            .kind = ZY_AST_BINARY,
            .span = since(first.begin),
            .as.binary = {.op = op, .left = left, .right = right}});
    }
    return left;
}

static const ZyAstNode *expression(void)
{
    return expression_from(word());
}

static const ZyAstNode *block(size_t indent, ZyAstKind kind);

static const ZyAstNode *statement(size_t indent)
{
    ZyAstSpec spec = {0};
    ZySpan first = word();
    if (is(first, "stop") || is(first, "skip")) {
        spec.kind = is(first, "stop") ? ZY_AST_STOP : ZY_AST_SKIP;
    } else if (is(first, "give") || is(first, "emit")) {
        spec.kind = is(first, "give") ? ZY_AST_GIVE : ZY_AST_EMIT;
        spec.as.single.expr = expression();
    } else if (is(first, "use")) {
        spec.kind = ZY_AST_USE;
        spec.as.module_name = word();
    } else if (is(first, "cycle")) {
        spec.kind = ZY_AST_CYCLE;
        spec.as.cycle.name = word();
        assert(is(word(), "within"));
        spec.as.cycle.source = expression();
        assert(take(':') && take('\n'));
        spec.as.cycle.body = block(indent + 4, ZY_AST_BLOCK);
    } else if (is(first, "func")) {
        const ZyAstNode *params[8];
        spec.kind = ZY_AST_FUNC;
        spec.as.func.name = word();
        assert(take('('));
        size_t count = 0;
        while (!take(')')) {
            assert(count < 8);
            params[count++] =
                make((ZyAstSpec){.kind = ZY_AST_NAME, .span = word()});
            take(',');
        }
        assert(take(':') && take('\n'));
        spec.as.func.body = block(indent + 4, ZY_AST_BLOCK);
        spec.as.func.params = (ZyAstList){params, count};
        spec.span = since(first.begin);
        return make(spec);
    } else {
        const ZyAstNode *value = expression_from(first);
        if (take('=')) {
            spec.kind = ZY_AST_ASSIGN;
            spec.as.assign.target = value;
            spec.as.assign.value = expression();
        } else {
            spec.kind = ZY_AST_EXPR_STMT;
            spec.as.single.expr = value;
        }
    }
    spec.span = since(first.begin);
    return make(spec);
}

static const ZyAstNode *block(size_t indent, ZyAstKind kind)
{
    const ZyAstNode *items[16];
    size_t count = 0;
    size_t begin = pos;
    while (src[pos] != '\0' && strspn(src + pos, " ") == indent) {
        assert(count < 16);
        items[count++] = statement(indent);
        if (src[pos] == '\n') {
            pos++;
        }
    }
    return make((ZyAstSpec){.kind = kind,
                            .span = since(begin),
                            .as.children = {items, count}});
}

static ZySemantic semantic;

static ZySemanticStatus analyze(const char *source)
{
    arena = zy_arena_create(zy_default_allocator(), 0);
    assert(arena != NULL);
    src = source;
    pos = 0;
    const ZyAstNode *module = block(0, ZY_AST_MODULE);
    assert(src[pos] == '\0');
    return zy_semantic_analyze(&semantic, module, source, strlen(source));
}

static void finish(void)
{
    zy_semantic_free(&semantic);
    zy_arena_destroy(arena);
}

static void expect_ok(const char *source)
{
    assert(analyze(source) == ZY_SEMANTIC_OK);
    finish();
}

/* The reported place must be exactly the given piece of the source. */
static void expect_error(const char *source, ZySemanticStatus status,
                         const char *place)
{
    assert(analyze(source) == status);
    assert(is(semantic.error, place));
    finish();
}

/* Resolves the last occurrence of the text in the scope of a function. */
static ZyNameRef last(size_t function, const char *text)
{
    const char *found = NULL;
    for (const char *p = src; (p = strstr(p, text)) != NULL; p++) {
        found = p;
    }
    assert(found != NULL);
    size_t begin = (size_t)(found - src);
    return zy_semantic_resolve(&semantic, semantic.functions[function].scope,
                               (ZySpan){0, begin, begin + strlen(text)});
}

static bool same(ZyNameRef ref, ZyNameKind kind, int index)
{
    return ref.kind == kind && ref.index == index;
}

static void test_names(void)
{
    expect_ok("");
    expect_ok("x = 10 + 20\nshow(x)\n");
    expect_error("show(abc)\n", ZY_SEMANTIC_UNKNOWN_NAME, "abc");
    expect_error("x = 1 + y\n", ZY_SEMANTIC_UNKNOWN_NAME, "y");
    expect_error("func f(a):\n    give a\nshow(a)\n", ZY_SEMANTIC_UNKNOWN_NAME,
                 "a");
    /* A global may be defined after the function that uses it. */
    expect_ok("func f():\n    give later\nlater = 5\nshow(f())\n");
    expect_ok("use math_utils\nshow(math_utils)\n");
    expect_error("func f(a, b, a):\n    give b\n", ZY_SEMANTIC_DUPLICATE_PARAM,
                 "a");
    /* A program may reuse a builtin name. */
    assert(analyze("len = 5\nshow(len)\n") == ZY_SEMANTIC_OK);
    assert(same(last(0, "len"), ZY_NAME_GLOBAL, 0));
    assert(last(0, "show").kind == ZY_NAME_BUILTIN);
    finish();
}

static void test_statement_places(void)
{
    expect_error("give 5\n", ZY_SEMANTIC_GIVE_OUTSIDE_FUNC, "give 5");
    expect_error("emit 1\n", ZY_SEMANTIC_EMIT_OUTSIDE_FUNC, "emit 1");
    expect_error("stop\n", ZY_SEMANTIC_STOP_OUTSIDE_CYCLE, "stop");
    expect_error("skip\n", ZY_SEMANTIC_SKIP_OUTSIDE_CYCLE, "skip");
    expect_error("cycle i within span(0, 5):\n    give i\n",
                 ZY_SEMANTIC_GIVE_OUTSIDE_FUNC, "give i");
    expect_ok("cycle i within span(0, 5):\n    show(i)\n    skip\n    stop\n");
    /* After a cycle, and in a function inside one, there is no cycle to stop. */
    expect_error("cycle i within span(0, 5):\n    show(i)\nstop\n",
                 ZY_SEMANTIC_STOP_OUTSIDE_CYCLE, "stop");
    expect_error("cycle i within span(0, 5):\n    func f():\n        stop\n",
                 ZY_SEMANTIC_STOP_OUTSIDE_CYCLE, "stop");
}

static void test_give_in_stream(void)
{
    /* In either order the give is reported. */
    expect_error("func f():\n    emit 1\n    give 5\n",
                 ZY_SEMANTIC_GIVE_IN_STREAM, "give 5");
    expect_error("func f():\n    give 5\n    emit 1\n",
                 ZY_SEMANTIC_GIVE_IN_STREAM, "give 5");
    expect_error("func f(n):\n    cycle i within span(0, n):\n        emit i\n"
                 "    give n\n",
                 ZY_SEMANTIC_GIVE_IN_STREAM, "give n");
    /* A nested function is separate from the stream around it. */
    expect_ok("func f():\n    func g():\n        give 5\n    emit g()\n");
}

static void test_slots_and_streams(void)
{
    assert(analyze("func numbers(limit, step):\n"
                   "    cycle n within span(0, limit):\n"
                   "        double = n + n\n"
                   "        emit double + step\n"
                   "func plain():\n"
                   "    func inner():\n"
                   "        emit 1\n"
                   "    give inner\n"
                   "show(n_total)\n"
                   "n_total = 0\n") == ZY_SEMANTIC_OK);
    assert(semantic.count == 4);
    const ZySemanticFunction *numbers = &semantic.functions[1];
    assert(numbers->arity == 2 && numbers->is_stream);
    /* The cycle has no scope of its own: 2 parameters and 2 locals. */
    assert(numbers->scope->count == 4);
    assert(same(last(1, "limit"), ZY_NAME_LOCAL, 0));
    assert(same(last(1, "step"), ZY_NAME_LOCAL, 1));
    assert(same(last(1, "double"), ZY_NAME_LOCAL, 3));
    /* emit in a nested function does not make the outer one a stream. */
    assert(!semantic.functions[2].is_stream && semantic.functions[3].is_stream);
    assert(!semantic.functions[0].is_stream);
    assert(zy_semantic_function(&semantic, numbers->node) == numbers);
    assert(zy_semantic_function(&semantic, NULL) == NULL);
    finish();
}

static void test_closures(void)
{
    /* LANGUAGE_SPEC.md 8.2 */
    assert(analyze("func make_multiplier(factor):\n"
                   "    func multiply(x):\n"
                   "        give factor + x\n"
                   "    give multiply\n"
                   "double = make_multiplier(2)\n"
                   "show(double(5))\n") == ZY_SEMANTIC_OK);
    assert(same(last(2, "factor"), ZY_NAME_CAPTURE, 0));
    assert(same(last(2, "x"), ZY_NAME_LOCAL, 0));
    const ZyScope *outer = semantic.functions[1].scope;
    const ZyScope *inner = semantic.functions[2].scope;
    assert(outer->symbols[0].captured && !outer->symbols[1].captured);
    assert(inner->capture_count == 1);
    assert(inner->captures[0].from_local && inner->captures[0].index == 0);
    finish();

    /* A captured name may be assigned further down in the outer function. */
    assert(analyze("func outer():\n"
                   "    func middle():\n"
                   "        func inner():\n"
                   "            give x\n"
                   "        give inner\n"
                   "    x = 1\n"
                   "    give middle\n") == ZY_SEMANTIC_OK);
    assert(same(last(3, "x"), ZY_NAME_CAPTURE, 0));
    assert(semantic.functions[1].scope->symbols[1].captured);
    assert(!semantic.functions[3].scope->captures[0].from_local);
    assert(semantic.functions[2].scope->captures[0].from_local);
    finish();

    /* Assignment in the nested function makes a separate local. */
    assert(analyze("func outer():\n"
                   "    x = 1\n"
                   "    func inner():\n"
                   "        x = 5\n"
                   "        show(x)\n"
                   "    inner()\n"
                   "    show(x)\n"
                   "outer()\n") == ZY_SEMANTIC_OK);
    assert(same(last(2, "x"), ZY_NAME_LOCAL, 0));
    assert(!semantic.functions[1].scope->symbols[0].captured);
    finish();

    /* Recursion: through a global and through a captured name. */
    assert(analyze("func outer(n):\n"
                   "    func loop(k):\n"
                   "        give loop(k) + outer(k)\n"
                   "    give loop(n)\n") == ZY_SEMANTIC_OK);
    assert(same(last(2, "loop"), ZY_NAME_CAPTURE, 0));
    assert(same(last(2, "outer"), ZY_NAME_GLOBAL, 0));
    finish();
}

static void test_bad_input_and_depth(void)
{
    assert(analyze("x = 1\n") == ZY_SEMANTIC_OK);
    const ZyAstNode *module = semantic.functions[0].node;
    const ZyAstNode *assign = zy_ast_view(module)->as.children.items[0];
    ZySemantic other;
    assert(zy_semantic_analyze(&other, NULL, src, 6) == ZY_SEMANTIC_BAD_INPUT);
    zy_semantic_free(&other);
    assert(zy_semantic_analyze(&other, assign, src, 5) == ZY_SEMANTIC_BAD_INPUT);
    zy_semantic_free(&other);
    assert(zy_semantic_analyze(&other, module, src, 3) == ZY_SEMANTIC_BAD_INPUT);
    zy_semantic_free(&other);
    finish();

    /* 1+1+1+... becomes a tree as deep as the number of operators. */
    size_t terms = 100000;
    char *text = malloc(terms * 2 + 1);
    assert(text != NULL);
    for (size_t i = 0; i < terms; i++) {
        memcpy(text + i * 2, "1+", 2);
    }
    text[terms * 2 - 1] = '\0';
    assert(analyze(text) == ZY_SEMANTIC_TOO_DEEP);
    finish();
    text[500 * 2 - 1] = '\0';
    expect_ok(text);
    free(text);
}

int main(void)
{
    test_names();
    test_statement_places();
    test_give_in_stream();
    test_slots_and_streams();
    test_closures();
    test_bad_input_and_depth();
    puts("semantic: 6 tests passed");
    return 0;
}
