#include "test_parser.h"
#include <stdlib.h>
#include <stdio.h>

void *zy_arena_alloc(ZyAstArena *arena, size_t bytes)
{
    if (arena->used == arena->limit) return NULL;
    void *ptr = malloc(bytes);
    assert(ptr);
    arena->allocations[arena->used++] = ptr;
    return ptr;
}

void test_reset(ZyAstArena *arena)
{
    while (arena->used) free(arena->allocations[--arena->used]);
}

static void example(void)
{
    ZyAstArena arena = {.limit = 512};
    ZySource src = source("x = 10 + 20\nshow(x)");
    ZyParseResult r = zy_parse_program(src, &arena);
    const ZyAstSpec *module = view(r.root, ZY_AST_MODULE);
    check_span(module->span, 0, 19);
    assert(!r.error && module->as.children.count == 2);
    const ZyAstSpec *assign = view(module->as.children.items[0], ZY_AST_ASSIGN);
    check_span(assign->span, 0, 11);
    assert(!assign->as.assign.is_sealed);
    check_span(view(assign->as.assign.target, ZY_AST_NAME)->span, 0, 1);
    const ZyAstSpec *sum = view(assign->as.assign.value, ZY_AST_BINARY);
    check_span(sum->as.binary.op, 7, 8);
    check_span(view(sum->as.binary.left, ZY_AST_LITERAL)->span, 4, 6);
    check_span(view(sum->as.binary.right, ZY_AST_LITERAL)->span, 9, 11);
    const ZyAstSpec *stmt = view(module->as.children.items[1], ZY_AST_EXPR_STMT);
    const ZyAstSpec *call = view(stmt->as.single.expr, ZY_AST_CALL);
    check_span(call->span, 12, 19);
    check_span(view(call->as.call.callee, ZY_AST_NAME)->span, 12, 16);
    assert(call->as.call.args.count == 1);
    check_span(view(call->as.call.args.items[0], ZY_AST_NAME)->span, 17, 18);
    test_reset(&arena);
}

static const ZyAstNode *child(const ZyAstNode *block, size_t index)
{
    ZyAstList list = view(block, ZY_AST_BLOCK)->as.children;
    assert(index < list.count);
    return list.items[index];
}

static void async_function(void)
{
    ZySource src = source("async func load(f, x):\n    give await f() + x");
    ZyAstArena arena = {.limit = 512};
    ZyParseResult r = zy_parse_program(src, &arena);
    assert(!r.error);
    const ZyAstSpec *fn = view(view(r.root, ZY_AST_MODULE)->as.children.items[0], ZY_AST_FUNC);
    assert(fn->as.func.is_async && fn->as.func.params.count == 2);
    check_span(fn->span, 0, src.length);
    check_span(fn->as.func.name, 11, 15);
    const ZyAstSpec *give = view(child(fn->as.func.body, 0), ZY_AST_GIVE);
    const ZyAstSpec *sum = view(give->as.single.expr, ZY_AST_BINARY);
    check_span(sum->as.binary.op, 42, 43);
    const ZyAstSpec *awaited = view(sum->as.binary.left, ZY_AST_UNARY);
    check_span(awaited->as.unary.op, 32, 37);
    check_span(awaited->span, 32, 41);
    check_span(view(awaited->as.unary.operand, ZY_AST_CALL)->span, 38, 41);
    check_span(view(sum->as.binary.right, ZY_AST_NAME)->span, 44, 45);
    test_reset(&arena);
}

static void nested(void)
{
    ZySource src = source("func f(items, x):\r\n"
        "    when x:\n"
        "        until x:\n"
        "            null\n"
        "    maybe items:\n"
        "        emit items[0].v\n"
        "    else:\n"
        "        give nil\n"
        "seal y = f(a, b)\n"
        "y[1].v = \"ёж\"\n"
        "cycle x within y:\n"
        "    skip\n"
        "    stop\n");
    ZyAstArena arena = {.limit = 512};
    ZyParseResult r = zy_parse_program(src, &arena);
    ZyAstList list = view(r.root, ZY_AST_MODULE)->as.children;
    assert(list.count == 4);
    const ZyAstSpec *fn = view(list.items[0], ZY_AST_FUNC);
    assert(!fn->as.func.is_async && fn->as.func.params.count == 2);
    check_span(fn->as.func.name, 5, 6);
    check_span(view(fn->as.func.params.items[0], ZY_AST_NAME)->span, 7, 12);
    check_span(view(fn->as.func.params.items[1], ZY_AST_NAME)->span, 14, 15);
    const ZyAstSpec *when = view(child(fn->as.func.body, 0), ZY_AST_WHEN);
    const ZyAstSpec *until = view(child(when->as.when.body, 0), ZY_AST_UNTIL);
    view(child(until->as.until.body, 0), ZY_AST_NULL);
    assert(when->as.when.maybe.count == 1);
    const ZyAstSpec *arm = view(when->as.when.maybe.items[0], ZY_AST_WHEN);
    const ZyAstSpec *emit = view(child(arm->as.when.body, 0), ZY_AST_EMIT);
    const ZyAstSpec *member = view(emit->as.single.expr, ZY_AST_MEMBER);
    view(member->as.member.object, ZY_AST_INDEX);
    const ZyAstSpec *give = view(child(when->as.when.else_body, 0), ZY_AST_GIVE);
    view(give->as.single.expr, ZY_AST_LITERAL);
    check_span(fn->span, 0, (size_t)(strstr(src.bytes, "\nseal") - src.bytes));
    const ZyAstSpec *sealed = view(list.items[1], ZY_AST_ASSIGN);
    assert(sealed->as.assign.is_sealed && view(sealed->as.assign.value, ZY_AST_CALL)->as.call.args.count == 2);
    const ZyAstSpec *set = view(list.items[2], ZY_AST_ASSIGN);
    view(set->as.assign.target, ZY_AST_MEMBER);
    const ZyAstSpec *literal = view(set->as.assign.value, ZY_AST_LITERAL);
    assert(literal->span.end - literal->span.begin == strlen("\"ёж\""));
    const ZyAstSpec *cycle = view(list.items[3], ZY_AST_CYCLE);
    view(child(cycle->as.cycle.body, 0), ZY_AST_SKIP);
    view(child(cycle->as.cycle.body, 1), ZY_AST_STOP);

    size_t allocations = arena.used;
    test_reset(&arena);
    for (arena.limit = 0; arena.limit < allocations; arena.limit++) {
        r = zy_parse_program(src, &arena);
        assert(!r.root && strcmp(r.error, "out of memory") == 0 && arena.used == arena.limit);
        test_reset(&arena);
    }
}

static void blueprint(void)
{
    ZySource src = source("use animals\nblueprint Dog(Animal):\n"
                          "    func speak(this):\n        give this.sound\n");
    ZyAstArena arena = {.limit = 512};
    ZyAstList list = view(zy_parse_program(src, &arena).root, ZY_AST_MODULE)->as.children;
    assert(list.count == 2);
    check_span(view(list.items[0], ZY_AST_USE)->as.module_name, 4, 11);
    const ZyAstSpec *type = view(list.items[1], ZY_AST_BLUEPRINT);
    assert(type->as.blueprint.bases.count == 1);
    check_span(view(type->as.blueprint.bases.items[0], ZY_AST_NAME)->span, 26, 32);
    const ZyAstSpec *fn = view(child(type->as.blueprint.body, 0), ZY_AST_FUNC);
    assert(fn->as.func.params.count == 1);
    view(fn->as.func.params.items[0], ZY_AST_NAME);
    const ZyAstSpec *give = view(child(fn->as.func.body, 0), ZY_AST_GIVE);
    view(view(give->as.single.expr, ZY_AST_MEMBER)->as.member.object, ZY_AST_NAME);
    test_reset(&arena);
}

static void attempts(void)
{
    ZySource src = source("attempt:\n    trigger \"x\"\nrescue:\n    skip\nensure:\n"
                          "    attempt:\n        null\n    ensure:\n        stop\n");
    ZyAstArena arena = {.limit = 512};
    ZyParseResult parsed = zy_parse_program(src, &arena);
    assert(parsed.root && !parsed.error);
    ZyAstList list = view(parsed.root, ZY_AST_MODULE)->as.children;
    assert(list.count == 1);
    const ZyAstSpec *outer = view(list.items[0], ZY_AST_ATTEMPT);
    view(child(outer->as.attempt.body, 0), ZY_AST_TRIGGER);
    view(child(outer->as.attempt.rescue, 0), ZY_AST_SKIP);
    const ZyAstSpec *inner = view(child(outer->as.attempt.ensure, 0), ZY_AST_ATTEMPT);
    assert(inner->as.attempt.ensure && !inner->as.attempt.rescue);
    view(child(inner->as.attempt.ensure, 0), ZY_AST_STOP);
    test_reset(&arena);

    const char *bad[] = {
        "attempt:\n    null\n",
        "attempt:\n    null\nensure:\n    null\nrescue:\n    null\n",
        "rescue:\n    null\n",
        "trigger\n"
    };
    const char *messages[] = {
        "expected rescue or ensure", "expected operand", "expected operand", "expected operand"
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        parsed = zy_parse_program(source(bad[i]), &arena);
        assert(!parsed.root && parsed.error && strstr(parsed.error, messages[i]));
        test_reset(&arena);
    }
}

static void compound_assignments(void)
{
    const char *ops[] = {"+", "-", "*", "/", "//", "%", "**"};
    ZyAstArena arena = {.limit = 512};
    for (size_t i = 0; i < sizeof ops / sizeof *ops; i++) {
        char text[32];
        snprintf(text, sizeof text, "x %s= 2 + 3", ops[i]);
        ZyParseResult r = zy_parse_program(source(text), &arena);
        assert(!r.error);
        const ZyAstSpec *module = view(r.root, ZY_AST_MODULE);
        const ZyAstSpec *assign = view(module->as.children.items[0], ZY_AST_ASSIGN);
        const ZyAstSpec *binary = view(assign->as.assign.value, ZY_AST_BINARY);
        check_span(view(assign->as.assign.target, ZY_AST_NAME)->span, 0, 1);
        check_span(view(binary->as.binary.left, ZY_AST_NAME)->span, 0, 1);
        check_span(binary->as.binary.op, 2, 2 + strlen(ops[i]));
        view(binary->as.binary.right, ZY_AST_BINARY);
        test_reset(&arena);
    }
}

static void aggregate_syntax(void)
{
    ZyAstArena arena = {.limit = 512};
    ZyParseResult r = zy_parse_program(source("items = [1, 2]\nitems[0] += 3\nuser.name *= 2\n"), &arena);
    assert(r.root && !r.error);
    ZyAstList statements = view(r.root, ZY_AST_MODULE)->as.children;
    const ZyAstSpec *list = view(view(statements.items[0], ZY_AST_ASSIGN)->as.assign.value, ZY_AST_LIST);
    assert(list->as.children.count == 2);
    const ZyAstSpec *index = view(statements.items[1], ZY_AST_ASSIGN);
    assert(index->as.assign.compound_op.end - index->as.assign.compound_op.begin == 2);
    view(index->as.assign.target, ZY_AST_INDEX);
    const ZyAstSpec *member = view(statements.items[2], ZY_AST_ASSIGN);
    assert(member->as.assign.compound_op.end - member->as.assign.compound_op.begin == 2);
    view(member->as.assign.target, ZY_AST_MEMBER);
    test_reset(&arena);

    ZySource src = source("x = {(1,): {1, 2,}, (): ([1][::2], a[1:-1],),}\n");
    r = zy_parse_program(src, &arena);
    assert(r.root && !r.error);
    const ZyAstNode *stmt = view(r.root, ZY_AST_MODULE)->as.children.items[0];
    ZyAstList map = view(view(stmt, ZY_AST_ASSIGN)->as.assign.value, ZY_AST_MAP)->as.children;
    assert(map.count == 4);
    assert(view(map.items[0], ZY_AST_TUPLE)->as.children.count == 1);
    assert(view(map.items[1], ZY_AST_SET)->as.children.count == 2);
    assert(view(map.items[2], ZY_AST_TUPLE)->as.children.count == 0);
    ZyAstList items = view(map.items[3], ZY_AST_TUPLE)->as.children;
    const ZyAstSpec *slice = view(items.items[0], ZY_AST_SLICE);
    assert(!slice->as.slice.start && !slice->as.slice.stop && slice->as.slice.step);
    view(slice->as.slice.object, ZY_AST_LIST);
    slice = view(items.items[1], ZY_AST_SLICE);
    assert(slice->as.slice.start && slice->as.slice.stop && !slice->as.slice.step);
    size_t allocations = arena.used;
    test_reset(&arena);
    for (arena.limit = 0; arena.limit < allocations; arena.limit++) {
        r = zy_parse_program(src, &arena);
        assert(!r.root && r.error && !strcmp(r.error, "out of memory"));
        test_reset(&arena);
    }
}

static void blueprint_meta(void)
{
    ZyAstArena arena = {.limit = 512};
    ZyParseResult r = zy_parse_program(source("blueprint User(Base, meta=Meta):\n    func init(this):\n        null\n"), &arena);
    assert(r.root && !r.error);
    const ZyAstSpec *type = view(view(r.root, ZY_AST_MODULE)->as.children.items[0], ZY_AST_BLUEPRINT);
    assert(type->as.blueprint.bases.count == 1);
    assert(view(type->as.blueprint.meta, ZY_AST_NAME));
    test_reset(&arena);
    const char *bad[] = {
        "blueprint User(meta=Meta, Base):\n    null\n",
        "blueprint User(meta=Meta, meta=Other):\n    null\n",
        "blueprint User(Base, metaclass=Meta):\n    null\n",
        "blueprint User(Base, meta=):\n    null\n",
        "blueprint User(Base, Other):\n    null\n"
    };
    const char *messages[] = {
        "meta clause must be last", "duplicate meta clause",
        "expected base name or meta=Name", "expected metaclass name",
        "blueprint supports at most one base"
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        r = zy_parse_program(source(bad[i]), &arena);
        assert(!r.root && r.error && strstr(r.error, messages[i]));
        test_reset(&arena);
    }
}

static void check_text(ZySource src, ZySourceSpan span, const char *expected)
{
    assert(span.end - span.begin == strlen(expected));
    assert(memcmp(src.bytes + span.begin, expected, strlen(expected)) == 0);
}

static void annotations(void)
{
    ZySource src = source("x: whole = 1 + 2\n"
                          "seal y : real = x\n"
                          "z = nil\n"
                          "func f(a: text, b, c: nil):\n    d: list = [a]\n    give d\n"
                          "blueprint P:\n    age: octet = 7\n"
                          "    func g(this, n: whole):\n        give n\n"
                          "seal scores: vector[whole] = [90, 85, 100]\n"
                          "func first(v: vector[text], i: whole):\n    give v[i]\n");
    ZyAstArena arena = {.limit = 512};
    ZyParseResult r = zy_parse_program(src, &arena);
    assert(r.root && !r.error);
    ZyAstList list = view(r.root, ZY_AST_MODULE)->as.children;
    assert(list.count == 7);

    const ZyAstSpec *x = view(list.items[0], ZY_AST_ASSIGN);
    check_span(x->span, 0, 16);
    check_span(view(x->as.assign.target, ZY_AST_NAME)->span, 0, 1);
    check_span(x->as.assign.type_name, 3, 8);
    view(x->as.assign.value, ZY_AST_BINARY);
    assert(!x->as.assign.is_sealed);
    const ZyAstSpec *y = view(list.items[1], ZY_AST_ASSIGN);
    assert(y->as.assign.is_sealed);
    check_text(src, y->as.assign.type_name, "real");
    assert(view(list.items[2], ZY_AST_ASSIGN)->as.assign.type_name.end == 0);

    const ZyAstSpec *f = view(list.items[3], ZY_AST_FUNC);
    assert(f->as.func.params.count == 3);
    const ZyAstSpec *a = view(f->as.func.params.items[0], ZY_AST_NAME);
    check_text(src, a->span, "a"); /* the name only, without its type */
    check_text(src, a->as.name.type_name, "text");
    assert(view(f->as.func.params.items[1], ZY_AST_NAME)->as.name.type_name.end == 0);
    check_text(src, view(f->as.func.params.items[2], ZY_AST_NAME)->as.name.type_name, "nil");
    check_text(src, view(child(f->as.func.body, 0), ZY_AST_ASSIGN)->as.assign.type_name, "list");

    const ZyAstSpec *type = view(list.items[4], ZY_AST_BLUEPRINT);
    check_text(src, view(child(type->as.blueprint.body, 0), ZY_AST_ASSIGN)->as.assign.type_name,
               "octet");
    const ZyAstSpec *g = view(child(type->as.blueprint.body, 1), ZY_AST_FUNC);
    check_text(src, view(g->as.func.params.items[1], ZY_AST_NAME)->as.name.type_name, "whole");
    assert(!x->as.assign.element_type.end && !a->as.name.element_type.end);
    const ZyAstSpec *scores = view(list.items[5], ZY_AST_ASSIGN);
    check_text(src, scores->as.assign.type_name, "vector");
    check_text(src, scores->as.assign.element_type, "whole");
    assert(scores->as.assign.is_sealed);
    view(scores->as.assign.value, ZY_AST_LIST);
    const ZyAstSpec *first = view(list.items[6], ZY_AST_FUNC);
    const ZyAstSpec *v = view(first->as.func.params.items[0], ZY_AST_NAME);
    check_text(src, v->span, "v");
    check_text(src, v->as.name.type_name, "vector");
    check_text(src, v->as.name.element_type, "text");

    size_t allocations = arena.used;
    test_reset(&arena);
    for (arena.limit = 0; arena.limit < allocations; arena.limit++) {
        r = zy_parse_program(src, &arena);
        assert(!r.root && strcmp(r.error, "out of memory") == 0);
        test_reset(&arena);
    }
}

static void errors(void)
{
    const struct { const char *text, *error; size_t begin, end; } cases[] = {
        {"async", "expected func after async", 5, 5},
        {"async load()", "expected func after async", 6, 10},
        {"await", "expected operand", 5, 5},
        {"x = await )", "expected operand", 10, 11},
        {"x +=", "expected operand", 4, 4},
        {"when x:\nx", "expected indent", 8, 9}, {"until x\n", "expected colon", 7, 8},
        {"func f(a,):", "expected parameter name", 9, 10},
        {"x = (2 + )", "expected operand", 9, 10}, {"f(1", "expected )", 1, 2},
        {"f(1]", "expected )", 3, 4}, {"a[2)", "expected ]", 3, 4},
        {"seal x.y = 1", "expected =", 6, 7}, {"1 = x", "invalid assignment target", 0, 1},
        {"a<b<c", "chained comparison", 3, 4}, {"a + not b", "expected operand", 4, 7},
        {"emit @", "invalid token", 5, 6}, {"give\r\n", "expected operand", 4, 6},
        {"x = ", "expected operand", 4, 4}, {"f(1,)", "expected operand", 4, 5},
        {"x: = 1", "expected type name", 3, 4}, {"x: 5 = 1", "expected type name", 3, 4},
        {"x: whole", "expected =", 8, 8}, {"x: whole += 1", "expected =", 9, 11},
        {"x: vector[] = []", "expected element type", 10, 11},
        {"x: vector[whole, text] = []", "expected ] after element type", 15, 16},
        {"x: vector[whole = []", "expected ] after element type", 16, 17},
        {"seal x: = 1", "expected type name", 8, 9}, {"seal x: whole", "expected =", 13, 13},
        {"a.b: whole = 1", "only a name can have a type", 3, 4},
        {"a[0]: whole = 1", "only a name can have a type", 4, 5},
        {"f(x): whole = 1", "only a name can have a type", 4, 5},
        {"func f(a:):", "expected type name", 9, 10},
        {"func f(a: whole b):", "expected )", 16, 17},
        {"blueprint B(A: whole):", "expected )", 13, 14}
    };
    ZyAstArena arena = {.limit = 512};
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        ZyParseResult r = zy_parse_program(source(cases[i].text), &arena);
        assert(!r.root && r.error && strcmp(r.error, cases[i].error) == 0);
        check_span(r.span, cases[i].begin, cases[i].end);
        if (strchr(cases[i].text, '@')) assert(r.lex_error == ZY_LEX_ERR_BAD_CHAR);
        test_reset(&arena);
    }
    ZyParseResult empty = zy_parse_program((ZySource){NULL, 0, 37}, &arena);
    check_span(view(empty.root, ZY_AST_MODULE)->span, 0, 0);
    test_reset(&arena);
}

int main(void)
{
    test_pratt();
    async_function();
    aggregate_syntax();
    blueprint_meta();
    example();
    nested();
    blueprint();
    compound_assignments();
    attempts();
    annotations();
    errors();
    puts("Parser integration tests passed");
}
