#undef NDEBUG /* keep assert active in Release builds */
#include "memory/arena.h"
#include "zyron/semantic.h"

#include <assert.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A tiny parser for these tests only: names, literals, operators without
 * precedence, calls, a.b, a[i], annotations and the statements the AST has. Replace it with Zaynab's parser when it lands. */
static ZyAstArena *arena;
static const char *src;
static size_t pos;

static ZySourceSpan since(size_t begin)
{
    return (ZySourceSpan){.begin = begin, .end = pos};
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

static ZySourceSpan word(void)
{
    while (src[pos] == ' ') {
        pos++;
    }
    size_t begin = pos;
    if (src[pos] == '"' || src[pos] == '\'') {
        do {
            pos++;
        } while (src[pos] != src[begin]);
        pos++;
        return since(begin);
    }
    bool number = isdigit((unsigned char)src[pos]);
    while (isalnum((unsigned char)src[pos]) || src[pos] == '_' ||
           (number && src[pos] == '.')) {
        pos++;
    }
    assert(pos > begin);
    return since(begin);
}

static bool is(ZySourceSpan span, const char *text)
{
    size_t size = strlen(text);
    return span.end - span.begin == size &&
           memcmp(src + span.begin, text, size) == 0;
}

/* Skips a whole line start like "    else" when it is the next one. */
static bool take_line(size_t indent, const char *text)
{
    if (strspn(src + pos, " ") != indent ||
        strncmp(src + pos + indent, text, strlen(text)) != 0) {
        return false;
    }
    pos += indent + strlen(text);
    return true;
}

static const ZyAstNode *expression(void);

static const ZyAstNode *operand(ZySourceSpan first)
{
    char start = src[first.begin];
    bool literal = isdigit((unsigned char)start) || start == '"' || start == '\'' ||
                   is(first, "nil") || is(first, "true") || is(first, "false");
    const ZyAstNode *node = make((ZyAstSpec){
        .kind = literal ? ZY_AST_LITERAL : ZY_AST_NAME, .span = first});
    while (src[pos] == '(' || src[pos] == '[' || src[pos] == '.') {
        if (src[pos] != '(') {
            ZyAstSpec spec = {.kind = src[pos] == '[' ? ZY_AST_INDEX : ZY_AST_MEMBER};
            pos++;
            if (spec.kind == ZY_AST_INDEX) {
                spec.as.index.object = node;
                spec.as.index.index = expression();
                assert(take(']'));
            } else {
                spec.as.member.object = node;
                spec.as.member.name = word();
            }
            spec.span = since(first.begin);
            node = make(spec);
            continue;
        }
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

static bool take_operator(ZySourceSpan *op)
{
    /* Longer spellings first. */
    static const char *const all[] = {
        "not within", "within", "and", "or", "shl", "shr", "??", "**", "//", "==",
        "!=", "<=", ">=", "<", ">", "+", "-", "*", "/", "%", "&", "|", "^"};
    while (src[pos] == ' ') {
        pos++;
    }
    for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++) {
        if (strncmp(src + pos, all[i], strlen(all[i])) == 0) {
            pos += strlen(all[i]);
            *op = since(pos - strlen(all[i]));
            return true;
        }
    }
    return false;
}

static const ZyAstNode *expression_from(ZySourceSpan first)
{
    const ZyAstNode *left = operand(first);
    ZySourceSpan op;
    while (take_operator(&op)) {
        const ZyAstNode *right = operand(word());
        left = make((ZyAstSpec){
            .kind = ZY_AST_BINARY,
            .span = since(first.begin),
            .as.binary = {.op = op,
                          .left = left,
                          .right = right,
                          .code = is(op, "not within") ? ZY_AST_OP_NOT_WITHIN
                                                       : ZY_AST_OP_TOKEN}});
    }
    return left;
}

static const ZyAstNode *expression(void)
{
    if (take('[')) {
        size_t begin = pos - 1;
        const ZyAstNode *items[8];
        size_t count = 0;
        while (!take(']')) {
            assert(count < 8);
            items[count++] = expression();
            take(',');
        }
        return make((ZyAstSpec){.kind = ZY_AST_LIST,
                                .span = since(begin),
                                .as.children = {items, count}});
    }
    size_t start = pos;
    if (take('-') || take('+') || take('~') || take_line(0, "not ") || take_line(0, "await ")) {
        ZySourceSpan op = since(start);
        op.end -= src[pos - 1] == ' ';
        const ZyAstNode *value = operand(word());
        return make((ZyAstSpec){.kind = ZY_AST_UNARY,
                                .span = since(op.begin),
                                .as.unary = {op, value}});
    }
    return expression_from(word());
}

static const ZyAstNode *block(size_t indent, ZyAstKind kind);

static const ZyAstNode *body(size_t indent)
{
    assert(take(':') && take('\n'));
    return block(indent + 4, ZY_AST_BLOCK);
}

static const ZyAstNode *when(size_t indent, size_t begin)
{
    const ZyAstNode *maybe[4];
    ZyAstSpec spec = {.kind = ZY_AST_WHEN};
    spec.as.when.condition = expression();
    spec.as.when.body = body(indent);
    size_t count = 0;
    size_t start = pos + indent;
    while (take_line(indent, "maybe ")) {
        assert(count < 4);
        ZyAstSpec branch = {.kind = ZY_AST_WHEN};
        branch.as.when.condition = expression();
        branch.as.when.body = body(indent);
        branch.span = since(start);
        maybe[count++] = make(branch);
        start = pos + indent;
    }
    if (take_line(indent, "else")) {
        spec.as.when.else_body = body(indent);
    }
    spec.as.when.maybe = (ZyAstList){maybe, count};
    spec.span = since(begin);
    return make(spec); /* copies the list */
}

static ZySourceSpan annotation(void)
{
    return take(':') ? word() : (ZySourceSpan){0};
}

static const ZyAstNode *statement(size_t indent)
{
    ZyAstSpec spec = {0};
    ZySourceSpan first = word();
    if (is(first, "stop") || is(first, "skip")) {
        spec.kind = is(first, "stop") ? ZY_AST_STOP : ZY_AST_SKIP;
    } else if (is(first, "give") || is(first, "emit") || is(first, "trigger")) {
        spec.kind = is(first, "give")   ? ZY_AST_GIVE
                    : is(first, "emit") ? ZY_AST_EMIT
                                        : ZY_AST_TRIGGER;
        spec.as.single.expr = expression();
    } else if (is(first, "null")) {
        spec.kind = ZY_AST_NULL;
    } else if (is(first, "seal")) {
        spec.kind = ZY_AST_ASSIGN;
        spec.as.assign.is_sealed = true;
        spec.as.assign.target = expression();
        spec.as.assign.type_name = annotation();
        assert(take('='));
        spec.as.assign.value = expression();
    } else if (is(first, "when")) {
        return when(indent, first.begin);
    } else if (is(first, "attempt")) {
        spec.kind = ZY_AST_ATTEMPT;
        spec.as.attempt.body = body(indent);
        if (take_line(indent, "rescue")) {
            spec.as.attempt.rescue = body(indent);
        }
        if (take_line(indent, "ensure")) {
            spec.as.attempt.ensure = body(indent);
        }
    } else if (is(first, "until")) {
        spec.kind = ZY_AST_UNTIL;
        spec.as.until.condition = expression();
        spec.as.until.body = body(indent);
    } else if (is(first, "use")) {
        spec.kind = ZY_AST_USE;
        spec.as.module_name = word();
    } else if (is(first, "cycle")) {
        spec.kind = ZY_AST_CYCLE;
        spec.as.cycle.name = word();
        assert(is(word(), "within"));
        spec.as.cycle.source = expression();
        spec.as.cycle.body = body(indent);
    } else if (is(first, "func") || is(first, "blueprint")) {
        const ZyAstNode *params[8];
        spec.kind = is(first, "func") ? ZY_AST_FUNC : ZY_AST_BLUEPRINT;
        ZySourceSpan name = word();
        assert(take('('));
        size_t count = 0;
        while (!take(')')) {
            assert(count < 8);
            ZyAstSpec name_spec = {.kind = ZY_AST_NAME, .span = word()};
            name_spec.as.name.type_name = annotation();
            const ZyAstNode *item = make(name_spec);
            if (spec.kind == ZY_AST_BLUEPRINT && take('=')) { /* meta=Name */
                spec.as.blueprint.meta =
                    make((ZyAstSpec){.kind = ZY_AST_NAME, .span = word()});
                continue;
            }
            params[count++] = item;
            take(',');
        }
        const ZyAstNode *content = body(indent);
        if (spec.kind == ZY_AST_FUNC) {
            spec.as.func.name = name;
            spec.as.func.params = (ZyAstList){params, count};
            spec.as.func.body = content;
        } else {
            spec.as.blueprint.name = name;
            spec.as.blueprint.bases = (ZyAstList){params, count};
            spec.as.blueprint.body = content;
        }
        spec.span = since(first.begin);
        return make(spec);
    } else {
        const ZyAstNode *value = expression_from(first);
        ZySourceSpan type_name = annotation();
        if (take('=')) {
            spec.as.assign.type_name = type_name;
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
                               (ZySourceSpan){0, begin, begin + strlen(text)});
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
    expect_ok("task = 1\nshow(cancel(task))\n"); /* used by feature/execution */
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

static void test_conditions(void)
{
    /* Branches have no scope of their own, so all names are visible after. */
    assert(analyze("func f(a):\n"
                   "    when a:\n"
                   "        x = 1\n"
                   "    maybe a + 1:\n"
                   "        y = 2\n"
                   "    maybe a + 2:\n"
                   "        z = 3\n"
                   "    else:\n"
                   "        when a:\n"
                   "            w = 4\n"
                   "    give x + y + z + w\n") == ZY_SEMANTIC_OK);
    assert(semantic.functions[1].scope->count == 5);
    assert(same(last(1, "w"), ZY_NAME_LOCAL, 4));
    finish();

    /* Every part is checked. */
    expect_error("when a1:\n    null\n", ZY_SEMANTIC_UNKNOWN_NAME, "a1");
    expect_error("when 1:\n    show(a2)\n", ZY_SEMANTIC_UNKNOWN_NAME, "a2");
    expect_error("when 1:\n    null\nmaybe a3:\n    null\n",
                 ZY_SEMANTIC_UNKNOWN_NAME, "a3");
    expect_error("when 1:\n    null\nmaybe 2:\n    show(a4)\n",
                 ZY_SEMANTIC_UNKNOWN_NAME, "a4");
    expect_error("when 1:\n    null\nelse:\n    show(a5)\n",
                 ZY_SEMANTIC_UNKNOWN_NAME, "a5");

    /* A condition is not a cycle, but it may be inside one. */
    expect_error("when 1:\n    stop\n", ZY_SEMANTIC_STOP_OUTSIDE_CYCLE, "stop");
    expect_ok("cycle i within span(0, 5):\n    when i:\n        stop\n"
              "    maybe 1:\n        skip\n    else:\n        stop\n");
    expect_error("func f():\n    when 1:\n        emit 1\n    else:\n"
                 "        give 2\n",
                 ZY_SEMANTIC_GIVE_IN_STREAM, "give 2");
}

static void test_until(void)
{
    expect_ok("i = 0\nuntil i:\n    n = i\n    when n:\n        skip\n"
              "    stop\nshow(n)\n");
    expect_error("until b1:\n    null\n", ZY_SEMANTIC_UNKNOWN_NAME, "b1");
    expect_error("until 1:\n    show(b2)\n", ZY_SEMANTIC_UNKNOWN_NAME, "b2");
    expect_error("until 1:\n    null\nskip\n", ZY_SEMANTIC_SKIP_OUTSIDE_CYCLE,
                 "skip");
}

static void test_seal(void)
{
    /* LANGUAGE_SPEC.md 4.3 */
    expect_ok("seal PI = 3\nshow(PI)\n");
    expect_error("seal PI = 3\nPI = 10\n", ZY_SEMANTIC_SEALED_REASSIGNED, "PI");
    expect_error("seal LIMIT = 10\nseal LIMIT = 20\n",
                 ZY_SEMANTIC_SEAL_DECLARED, "LIMIT");
    expect_error("x = 1\nseal x = 2\n", ZY_SEMANTIC_SEAL_DECLARED, "x");
    expect_error("func f(p):\n    seal p = 2\n", ZY_SEMANTIC_SEAL_DECLARED, "p");

    /* Everything that binds a name counts, also inside a block. */
    expect_error("seal i = 1\ncycle i within span(0, 5):\n    null\n",
                 ZY_SEMANTIC_SEALED_REASSIGNED, "i");
    expect_error("seal f = 1\nfunc f():\n    null\n",
                 ZY_SEMANTIC_SEALED_REASSIGNED, "f");
    expect_error("seal x = 1\nwhen x:\n    x = 2\n",
                 ZY_SEMANTIC_SEALED_REASSIGNED, "x");
    expect_error("when 1:\n    seal x = 1\nelse:\n    seal x = 2\n",
                 ZY_SEMANTIC_SEAL_DECLARED, "x");

    /* The binding is sealed, not the object. Another function may shadow it. */
    expect_ok("seal n = input()\nn[0] = 100\nn.size = 5\n");
    expect_ok("seal x = 1\nfunc f():\n    x = 2\n    give x\n");
}

static void test_index_and_member(void)
{
    /* The attribute name is not a variable, and neither target declares one. */
    expect_ok("a = input()\nshow(a.size + a[0].size)\n");
    assert(analyze("a = input()\na[0] = 5\na.size = 6\n") == ZY_SEMANTIC_OK);
    assert(semantic.functions[0].scope->count == 1);
    finish();
    expect_error("show(c1.size)\n", ZY_SEMANTIC_UNKNOWN_NAME, "c1");
    expect_error("a = 1\nshow(a[c2])\n", ZY_SEMANTIC_UNKNOWN_NAME, "c2");
    expect_error("show(c3[0])\n", ZY_SEMANTIC_UNKNOWN_NAME, "c3");
    expect_error("c4.size = 5\n", ZY_SEMANTIC_UNKNOWN_NAME, "c4");
    expect_error("c5[0] = 5\n", ZY_SEMANTIC_UNKNOWN_NAME, "c5");
    expect_error("a = 1\na[c6] = 5\n", ZY_SEMANTIC_UNKNOWN_NAME, "c6");
    expect_error("a = 1\na.size = c7\n", ZY_SEMANTIC_UNKNOWN_NAME, "c7");

    /* Changing an outer object captures the name instead of hiding it. */
    assert(analyze("func outer(list):\n"
                   "    func add(x):\n"
                   "        list[0] = x\n"
                   "    give add\n") == ZY_SEMANTIC_OK);
    assert(same(last(2, "list"), ZY_NAME_CAPTURE, 0));
    finish();
}

static void test_list(void)
{
    expect_ok("a = 1\nx = []\nx = [a, 2, [a + 1]]\ncycle i within [1, a]:\n    show([i])\n");
    expect_error("x = [1, d1]\n", ZY_SEMANTIC_UNKNOWN_NAME, "d1");
    expect_error("show([1, [d2]])\n", ZY_SEMANTIC_UNKNOWN_NAME, "d2");

    assert(analyze("func outer(a):\n"
                   "    func inner():\n"
                   "        give [a]\n"
                   "    give inner\n") == ZY_SEMANTIC_OK);
    assert(same(last(2, "a"), ZY_NAME_CAPTURE, 0));
    finish();
}

static void test_attempt(void)
{
    /* No block makes a scope, so every name stays visible afterwards. */
    assert(analyze("attempt:\n    a = 1\n    trigger a\n"
                   "rescue:\n    b = 2\nensure:\n    c = 3\n"
                   "show(a + b + c)\n") == ZY_SEMANTIC_OK);
    assert(semantic.functions[0].scope->count == 3);
    finish();
    expect_ok("attempt:\n    null\nensure:\n    null\n");

    expect_error("trigger e1\n", ZY_SEMANTIC_UNKNOWN_NAME, "e1");
    expect_error("attempt:\n    show(e2)\nrescue:\n    null\n",
                 ZY_SEMANTIC_UNKNOWN_NAME, "e2");
    expect_error("attempt:\n    null\nrescue:\n    show(e3)\n",
                 ZY_SEMANTIC_UNKNOWN_NAME, "e3");
    expect_error("attempt:\n    null\nensure:\n    show(e4)\n",
                 ZY_SEMANTIC_UNKNOWN_NAME, "e4");

    /* give, stop and skip may leave attempt and rescue. */
    expect_ok("func f():\n"
              "    cycle i within span(0, 5):\n"
              "        attempt:\n            stop\n"
              "        rescue:\n            skip\n"
              "    attempt:\n        give 1\n"
              "    rescue:\n        give 2\n");
    expect_error("attempt:\n    stop\nrescue:\n    null\n",
                 ZY_SEMANTIC_STOP_OUTSIDE_CYCLE, "stop");
}

static void test_leaving_ensure(void)
{
    expect_error("func f():\n    attempt:\n        null\n"
                 "    ensure:\n        give 1\n",
                 ZY_SEMANTIC_LEAVES_ENSURE, "give 1");
    expect_error("cycle i within span(0, 5):\n    attempt:\n        null\n"
                 "    ensure:\n        stop\n",
                 ZY_SEMANTIC_LEAVES_ENSURE, "stop");
    expect_error("cycle i within span(0, 5):\n    attempt:\n        null\n"
                 "    ensure:\n        when i:\n            skip\n",
                 ZY_SEMANTIC_LEAVES_ENSURE, "skip");
    /* A cycle or an attempt inside ensure does not make give possible. */
    expect_error("func f():\n    attempt:\n        null\n    ensure:\n"
                 "        until 1:\n            give 2\n",
                 ZY_SEMANTIC_LEAVES_ENSURE, "give 2");
    expect_error("func f():\n    attempt:\n        null\n    ensure:\n"
                 "        cycle i within span(0, 5):\n            give i\n",
                 ZY_SEMANTIC_LEAVES_ENSURE, "give i");
    expect_error("func f():\n    attempt:\n        null\n    ensure:\n"
                 "        attempt:\n            give 3\n"
                 "        rescue:\n            null\n",
                 ZY_SEMANTIC_LEAVES_ENSURE, "give 3");
    /* These stay inside ensure: its own cycle and its own function. */
    expect_ok("cycle i within span(0, 5):\n    attempt:\n        null\n    ensure:\n"
              "        cycle j within span(0, 5):\n"
              "            when j:\n                skip\n            stop\n"
              "        func g():\n            give 4\n");
    /* The ban ends together with the block. */
    expect_ok("func f():\n    attempt:\n        null\n    ensure:\n        null\n"
              "    give 5\n");
}

static void test_blueprint(void)
{
    /* LANGUAGE_SPEC.md 11 */
    assert(analyze("blueprint Animal():\n"
                   "    func init(this, name):\n"
                   "        this.name = name\n"
                   "blueprint Dog(Animal):\n"
                   "    null\n"
                   "    func speak(this):\n"
                   "        show(this.name)\n"
                   "dog = Dog(1)\n"
                   "dog.speak()\n") == ZY_SEMANTIC_OK);
    assert(semantic.functions[0].scope->count == 3); /* methods are not names */
    assert(semantic.count == 3 && semantic.functions[1].arity == 2);
    assert(same(last(0, "Dog"), ZY_NAME_GLOBAL, 1));
    finish();

    expect_error("blueprint Dog(d1):\n    null\n", ZY_SEMANTIC_UNKNOWN_NAME, "d1");
    expect_error("blueprint Dog():\n    func speak(this):\n        show(d2)\n",
                 ZY_SEMANTIC_UNKNOWN_NAME, "d2");
    /* A method is reached through this, not by its bare name. */
    expect_error("blueprint Dog():\n    func run(this):\n        null\n"
                 "    func go(this):\n        run(this)\n",
                 ZY_SEMANTIC_UNKNOWN_NAME, "run");
    expect_error("seal Dog = 1\nblueprint Dog():\n    null\n",
                 ZY_SEMANTIC_SEALED_REASSIGNED, "Dog");
    expect_error("cycle i within span(0, 5):\n    blueprint Dog():\n        stop\n",
                 ZY_SEMANTIC_BLUEPRINT_BODY, "stop");
}

static void test_class_fields(void)
{
    /* A field belongs to the class: it takes no slot and captures as usual. */
    assert(analyze("func make(n):\n"
                   "    blueprint Dog():\n"
                   "        legs = n + 1\n"
                   "        func count(this):\n"
                   "            give this.legs + n\n"
                   "    give Dog\n") == ZY_SEMANTIC_OK);
    assert(semantic.functions[1].scope->count == 2); /* n and Dog */
    assert(same(last(2, "n"), ZY_NAME_CAPTURE, 0));
    finish();
    /* It may share its name with a sealed variable outside. */
    expect_ok("seal legs = 2\nblueprint Dog():\n    legs = legs + 2\n");

    expect_error("blueprint Dog():\n    legs = f1\n", ZY_SEMANTIC_UNKNOWN_NAME, "f1");
    /* It is reached through this or the class, not by its bare name. */
    expect_error("blueprint Dog():\n    legs = 4\n    func count(this):\n        give legs\n",
                 ZY_SEMANTIC_UNKNOWN_NAME, "legs");
    expect_error("blueprint Dog():\n    legs = 4\nshow(legs)\n", ZY_SEMANTIC_UNKNOWN_NAME,
                 "legs");
    /* Only a plain name can be a field. */
    expect_error("d = 1\nblueprint Dog():\n    d.legs = 4\n", ZY_SEMANTIC_BLUEPRINT_BODY,
                 "d.legs = 4");
    expect_error("blueprint Dog():\n    seal legs = 4\n", ZY_SEMANTIC_BLUEPRINT_BODY,
                 "seal legs = 4");
    expect_error("blueprint Dog():\n    show(1)\n", ZY_SEMANTIC_BLUEPRINT_BODY, "show(1)");
}

static void test_metaclass(void)
{
    assert(analyze("func make(Meta):\n"
                   "    func inner():\n"
                   "        blueprint Dog(meta=Meta):\n"
                   "            null\n"
                   "    give inner\n") == ZY_SEMANTIC_OK);
    assert(same(last(2, "Meta"), ZY_NAME_CAPTURE, 0));
    finish();
    expect_ok("blueprint Audit():\n    null\nblueprint User():\n    null\n"
              "blueprint Student(User, meta=Audit):\n    null\n");
    expect_error("blueprint Dog(meta=m1):\n    null\n", ZY_SEMANTIC_UNKNOWN_NAME, "m1");
}

static void test_method_this(void)
{
    /* The place is the name of the method. */
    expect_error("blueprint Dog():\n    func run():\n        null\n",
                 ZY_SEMANTIC_METHOD_THIS, "run");
    expect_error("blueprint Dog():\n    func run(name):\n        null\n",
                 ZY_SEMANTIC_METHOD_THIS, "run");
    expect_error("blueprint Dog():\n    func run(name, this):\n        null\n",
                 ZY_SEMANTIC_METHOD_THIS, "run");
    expect_error("blueprint Dog():\n    func run(thisx):\n        null\n",
                 ZY_SEMANTIC_METHOD_THIS, "run");
    /* Every method is checked, not only the first one. */
    expect_error("blueprint Dog():\n    func go(this):\n        null\n"
                 "    func run(th):\n        null\n",
                 ZY_SEMANTIC_METHOD_THIS, "run");
    /* A function inside a method is not a method. */
    expect_ok("blueprint Dog():\n    func run(this):\n"
              "        func help(n):\n            give n\n"
              "        give help(this)\n");
}

static void test_empty_source(void)
{
    assert(analyze("") == ZY_SEMANTIC_OK);
    const ZyAstNode *module = semantic.functions[0].node;
    const char *const sources[] = {"", NULL};
    for (size_t i = 0; i < 2; i++) {
        ZySemantic other;
        assert(zy_semantic_analyze(&other, module, sources[i], 0) == ZY_SEMANTIC_OK);
        assert(other.source != NULL && other.count == 1);
        assert(other.functions[0].scope->count == 0);
        zy_semantic_free(&other);
    }
    finish();
}

/* place is the value, or the name bound by func, blueprint or use. */
static void expect_mismatch(const char *source, const char *place, ZyType expected,
                            ZyType found)
{
    assert(analyze(source) == ZY_SEMANTIC_TYPE_MISMATCH);
    assert(is(semantic.error, place));
    assert(semantic.expected == expected && semantic.found == found);
    finish();
}

static void test_annotations(void)
{
    expect_ok("a: whole = 20\nb: real = 15.5\nc: text = \"Z\"\nd: logic = true\n"
              "e: rune = 'Z'\nf: nil = nil\ng: list = [1, 2]\n");
    expect_ok("value: dynamic = 10\nvalue = \"Hello\"\n");
    expect_ok("value = 10\nvalue = \"Hello\"\n");
    expect_ok("price: real = 5\nprice = 1.5\n"); /* the only implicit conversion */

    expect_mismatch("x: whole = \"abc\"\n", "\"abc\"", ZY_TYPE_WHOLE, ZY_TYPE_TEXT);
    expect_mismatch("x: whole = 1.0\n", "1.0", ZY_TYPE_WHOLE, ZY_TYPE_REAL);
    expect_mismatch("x: whole = 1e3\n", "1e3", ZY_TYPE_WHOLE, ZY_TYPE_REAL);
    expect_mismatch("x: whole = nil\n", "nil", ZY_TYPE_WHOLE, ZY_TYPE_NIL);
    expect_mismatch("x: logic = 1\n", "1", ZY_TYPE_LOGIC, ZY_TYPE_WHOLE);
    expect_mismatch("x: text = 'a'\n", "'a'", ZY_TYPE_TEXT, ZY_TYPE_RUNE);
    expect_mismatch("seal x: text = [1]\n", "[1]", ZY_TYPE_TEXT, ZY_TYPE_LIST);
    expect_error("x: Whole = 1\n", ZY_SEMANTIC_UNKNOWN_TYPE, "Whole");
    expect_error("func f(a: int):\n    give a\n", ZY_SEMANTIC_UNKNOWN_TYPE, "int");
    /* An unknown name is reported before the type of the value. */
    expect_error("x: whole = y\n", ZY_SEMANTIC_UNKNOWN_NAME, "y");

    /* Every assignment in the scope is checked, wherever the annotation is. */
    expect_mismatch("x: whole = 1\nx = \"a\"\n", "\"a\"", ZY_TYPE_WHOLE, ZY_TYPE_TEXT);
    expect_mismatch("x = \"a\"\nx: whole = 1\n", "\"a\"", ZY_TYPE_WHOLE, ZY_TYPE_TEXT);
    expect_mismatch("x: whole = 1\nwhen x:\n    x = true\n", "true", ZY_TYPE_WHOLE,
                    ZY_TYPE_LOGIC);
    expect_ok("x: whole = 1\nx: whole = 2\n");
    expect_error("x: whole = 1\nx: text = \"a\"\n", ZY_SEMANTIC_TYPE_CONFLICT, "text");
    expect_error("x: dynamic = 1\nx: text = \"a\"\n", ZY_SEMANTIC_TYPE_CONFLICT, "text");
    /* The same name in a function is another variable. */
    expect_ok("x: whole = 1\nfunc f():\n    x = \"a\"\n    give x\n");

    expect_mismatch("func f(n: whole):\n    n = \"a\"\n", "\"a\"", ZY_TYPE_WHOLE,
                    ZY_TYPE_TEXT);
    expect_error("func f(n: whole):\n    n: text = \"a\"\n", ZY_SEMANTIC_TYPE_CONFLICT,
                 "text");
    expect_mismatch("f: whole = 1\nfunc f():\n    null\n", "f", ZY_TYPE_WHOLE,
                    ZY_TYPE_CALLABLE);
    expect_mismatch("F: whole = 1\nblueprint F():\n    null\n", "F", ZY_TYPE_WHOLE,
                    ZY_TYPE_CALLABLE);
    expect_mismatch("m: whole = 1\nuse m\n", "m", ZY_TYPE_WHOLE, ZY_TYPE_MODULE);
    expect_ok("f: callable = show\nfunc f():\n    null\n");

    /* A field has its own annotation, a method name is not in the scope. */
    expect_ok("run: whole = 1\nblueprint A():\n    legs: whole = 4\n    run = \"a\"\n"
              "    func run(this):\n        null\n");
    expect_mismatch("blueprint A():\n    legs: whole = \"a\"\n", "\"a\"", ZY_TYPE_WHOLE,
                    ZY_TYPE_TEXT);
    expect_error("blueprint A():\n    legs: int = 4\n", ZY_SEMANTIC_UNKNOWN_TYPE, "int");
}

static void test_octet_literals(void)
{
    expect_ok("a: octet = 0\na = 255\na = +7\na = -0\n");
    expect_error("a: octet = 256\n", ZY_SEMANTIC_OCTET_RANGE, "256");
    expect_error("a: octet = -1\n", ZY_SEMANTIC_OCTET_RANGE, "-1");
    expect_error("a: octet = 9223372036854775808\n", ZY_SEMANTIC_OCTET_RANGE,
                 "9223372036854775808"); /* INT64_MAX + 1 */
    expect_mismatch("a: octet = 1.0\n", "1.0", ZY_TYPE_OCTET, ZY_TYPE_REAL);
    /* Only a literal becomes an octet, a computed whole does not. */
    expect_mismatch("a: octet = 1 + 1\n", "1 + 1", ZY_TYPE_OCTET, ZY_TYPE_WHOLE);
    expect_mismatch("a: octet = 1\na = a + 1\n", "a + 1", ZY_TYPE_OCTET, ZY_TYPE_WHOLE);
    expect_ok("a: octet = 1\nb: octet = a\nc: whole = a + 1\n");
}

/* Nothing here fits nil, so the error tells which type the analyzer knows. */
static void test_expression_types(void)
{
    static const struct {
        const char *value;
        ZyType type; /* DYNAMIC: left to the run time */
    } cases[] = {
        {"w + 1", ZY_TYPE_WHOLE},     {"o * o", ZY_TYPE_WHOLE},
        {"w // 2", ZY_TYPE_WHOLE},    {"w % 2", ZY_TYPE_WHOLE},
        {"w / 2", ZY_TYPE_REAL},      {"w + r", ZY_TYPE_REAL},
        {"r - o", ZY_TYPE_REAL},      {"r ** 2", ZY_TYPE_REAL},
        {"w ** 2", ZY_TYPE_DYNAMIC}, /* 2 ** -1 is a real */
        {"w shl 1", ZY_TYPE_WHOLE},   {"w & o", ZY_TYPE_WHOLE},
        {"r & 1", ZY_TYPE_DYNAMIC},   {"t + t", ZY_TYPE_TEXT},
        {"t + 1", ZY_TYPE_DYNAMIC},   {"t * 2", ZY_TYPE_DYNAMIC},
        {"w == t", ZY_TYPE_LOGIC},    {"w < 1", ZY_TYPE_LOGIC},
        {"1 within d", ZY_TYPE_LOGIC}, {"1 not within d", ZY_TYPE_LOGIC},
        {"w and w", ZY_TYPE_DYNAMIC}, {"w ?? w", ZY_TYPE_DYNAMIC},
        {"d + 1", ZY_TYPE_DYNAMIC},   {"d", ZY_TYPE_DYNAMIC},
        {"-w", ZY_TYPE_WHOLE},        {"-o", ZY_TYPE_WHOLE},
        {"-r", ZY_TYPE_REAL},         {"~w", ZY_TYPE_WHOLE},
        {"~r", ZY_TYPE_DYNAMIC},      {"not w", ZY_TYPE_LOGIC},
        {"show(1)", ZY_TYPE_DYNAMIC}, {"d[0]", ZY_TYPE_DYNAMIC},
        {"d.w", ZY_TYPE_DYNAMIC},     {"show", ZY_TYPE_DYNAMIC},
        /* The result of a task, whatever the operand is. */
        {"await w", ZY_TYPE_DYNAMIC}, {"await 1", ZY_TYPE_DYNAMIC},
        {"await o", ZY_TYPE_DYNAMIC}, {"await r", ZY_TYPE_DYNAMIC},
        {"await t", ZY_TYPE_DYNAMIC}, {"await show(1)", ZY_TYPE_DYNAMIC},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        char source[256];
        snprintf(source, sizeof(source),
                 "w: whole = 1\no: octet = 1\nr: real = 1\nt: text = \"a\"\nd = 1\n"
                 "func f():\n    x: nil = %s\n",
                 cases[i].value);
        if (cases[i].type == ZY_TYPE_DYNAMIC) {
            expect_ok(source);
        } else {
            expect_mismatch(source, cases[i].value, ZY_TYPE_NIL, cases[i].type);
        }
    }
}

/* A bad await fails at run time, where rescue can catch it. */
static void test_await(void)
{
    expect_ok("attempt:\n    x: text = await 1\nrescue:\n    show(\"caught\")\n");
    expect_ok("x: octet = await 300\n");
    expect_ok("blueprint A():\n    f: list = await 1\n");
    expect_error("x: text = await abc\n", ZY_SEMANTIC_UNKNOWN_NAME, "abc");
}

/* What the compiler reads to decide where a run time check is needed. */
static void test_slot_types(void)
{
    assert(analyze("x: whole = 1\ny = 2\nfunc f(a, b: text):\n    c: real = a\n") ==
           ZY_SEMANTIC_OK);
    const ZyScope *globals = semantic.functions[0].scope;
    assert(globals->symbols[0].type == ZY_TYPE_WHOLE);
    assert(globals->symbols[1].type == ZY_TYPE_DYNAMIC);
    const ZyScope *f = semantic.functions[1].scope;
    assert(f->symbols[0].type == ZY_TYPE_DYNAMIC);
    assert(f->symbols[1].type == ZY_TYPE_TEXT);
    assert(f->symbols[2].type == ZY_TYPE_REAL);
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
    /* Without a source only an empty module is valid. */
    assert(zy_semantic_analyze(&other, module, NULL, 6) == ZY_SEMANTIC_BAD_INPUT);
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
    test_conditions();
    test_until();
    test_seal();
    test_index_and_member();
    test_list();
    test_attempt();
    test_leaving_ensure();
    test_blueprint();
    test_class_fields();
    test_metaclass();
    test_method_this();
    test_empty_source();
    test_annotations();
    test_octet_literals();
    test_expression_types();
    test_await();
    test_slot_types();
    test_bad_input_and_depth();
    puts("semantic: 23 tests passed");
    return 0;
}
