#include "ast.h"

/* Run the same checks when the project is built with -DNDEBUG. */
#undef NDEBUG
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    size_t live;
    bool fail;
} ZyTestStorage;

static void *zy_allocate(void *context, size_t bytes)
{
    ZyTestStorage *storage = context;
    if (storage->fail) {
        return NULL;
    }
    void *block = malloc(bytes);
    assert(block);
    ++storage->live;
    return block;
}

static void zy_release(void *context, void *block)
{
    ZyTestStorage *storage = context;
    assert(storage->live && block);
    --storage->live;
    free(block);
}

#ifdef ZY_AST_WITH_MEMORY
static ZyAstArena *zy_test_arena(ZyTestStorage *storage)
{
    /* Force a new block for each node so the next allocation can fail. */
    ZyAllocator allocator = {storage, zy_allocate, zy_release};
    ZyAstArena *arena = zy_arena_create(allocator, 1);
    assert(arena);
    return arena;
}
#else
/* Only the standalone test double knows this layout. */
struct ZyAstArena {
    ZyTestStorage *storage;
    void *blocks[24];
    size_t used;
};

static ZyAstArena *zy_test_arena(ZyTestStorage *storage)
{
    ZyAstArena *arena = zy_allocate(storage, sizeof(*arena));
    assert(arena);
    *arena = (ZyAstArena){.storage = storage};
    return arena;
}

void *zy_arena_alloc(ZyAstArena *arena, size_t bytes)
{
    assert(arena->used < sizeof(arena->blocks) / sizeof(arena->blocks[0]));
    void *block = zy_allocate(arena->storage, bytes);
    if (block) {
        arena->blocks[arena->used++] = block;
    }
    return block;
}

static void zy_arena_destroy(ZyAstArena *arena)
{
    while (arena->used) {
        zy_release(arena->storage, arena->blocks[--arena->used]);
    }
    zy_release(arena->storage, arena);
}
#endif

static ZySpan zy_span(size_t begin, size_t end)
{
    return (ZySpan){7, begin, end};
}

static void zy_text(const char *source, ZySpan span, const char *expected)
{
    assert(span.file_id == 7 && span.begin <= span.end && span.end <= strlen(source));
    assert(span.end - span.begin == strlen(expected));
    assert(memcmp(source + span.begin, expected, span.end - span.begin) == 0);
}

static const ZyAstNode *zy_build(ZyAstArena *arena, ZyAstSpec spec)
{
    const ZyAstNode *node = NULL;
    assert(zy_ast_make(arena, &spec, &node) == ZY_AST_OK);
    assert(node && zy_ast_view(node)->kind == spec.kind);
    return node;
}

static const ZyAstNode *zy_leaf(ZyAstArena *arena, ZyAstKind kind, size_t begin, size_t end)
{
    return zy_build(arena, (ZyAstSpec){.kind = kind, .span = zy_span(begin, end)});
}

static void zy_test_module(void)
{
    const char source[] = "x = 10 + 20\nshow(x)\n";
    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    const ZyAstNode *target = zy_leaf(arena, ZY_AST_NAME, 0, 1);
    const ZyAstNode *ten = zy_leaf(arena, ZY_AST_LITERAL, 4, 6);
    const ZyAstNode *twenty = zy_leaf(arena, ZY_AST_LITERAL, 9, 11);
    ZyAstSpec sum = {
        .kind = ZY_AST_BINARY, .span = zy_span(4, 11),
        .as.binary = {.op = zy_span(7, 8), .left = ten, .right = twenty}
    };
    const ZyAstNode *value = zy_build(arena, sum);
    const ZyAstNode *assign = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_ASSIGN, .span = zy_span(0, 11), .as.assign = {target, value}
    });
    const ZyAstNode *show = zy_leaf(arena, ZY_AST_NAME, 12, 16);
    const ZyAstNode *x = zy_leaf(arena, ZY_AST_NAME, 17, 18);
    const ZyAstNode *call = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_CALL, .span = zy_span(12, 19), .as.call = {show, {&x, 1}}
    });
    const ZyAstNode *stmt = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_EXPR_STMT, .span = zy_span(12, 19), .as.single.expr = call
    });
    const ZyAstNode *body[] = {assign, stmt};
    const ZyAstNode *module = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_MODULE, .span = zy_span(0, sizeof(source) - 1),
        .as.children = {body, 2}
    });
    body[0] = NULL;

    ZyAstList statements = zy_ast_view(module)->as.children;
    assert(statements.count == 2 && statements.items[0] == assign && statements.items[1] == stmt);
    const ZyAstSpec *first = zy_ast_view(statements.items[0]);
    assert(first->as.assign.target == target && first->as.assign.value == value);
    const ZyAstSpec *expr = zy_ast_view(first->as.assign.value);
    zy_text(source, expr->span, "10 + 20");
    zy_text(source, expr->as.binary.op, "+");
    assert(expr->as.binary.code == ZY_AST_OP_TOKEN);
    zy_text(source, zy_ast_view(expr->as.binary.left)->span, "10");
    zy_text(source, zy_ast_view(expr->as.binary.right)->span, "20");
    const ZyAstSpec *invoke = zy_ast_view(zy_ast_view(statements.items[1])->as.single.expr);
    zy_text(source, zy_ast_view(invoke->as.call.callee)->span, "show");
    assert(invoke->as.call.args.count == 1 && invoke->as.call.args.items[0] == x);
    assert(zy_ast_view(target)->span.begin == 0 && zy_ast_view(x)->span.begin == 17);
    zy_arena_destroy(arena);
    assert(!storage.live);
}

static void zy_test_lists(void)
{
    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    const ZyAstNode *f = zy_leaf(arena, ZY_AST_NAME, 0, 1);
    const ZyAstNode *a = zy_leaf(arena, ZY_AST_NAME, 2, 3);
    const ZyAstNode *b = zy_leaf(arena, ZY_AST_NAME, 5, 6);
    const ZyAstNode **args = malloc(2 * sizeof(*args));
    assert(args);
    args[0] = a;
    args[1] = b;
    ZyAstSpec spec = {
        .kind = ZY_AST_CALL, .span = zy_span(0, 7), .as.call = {f, {args, 2}}
    };
    const ZyAstNode *call = zy_build(arena, spec);
    args[0] = NULL;
    free(args);
    spec.as.call.args = (ZyAstList){NULL, 0};
    ZyAstList saved = zy_ast_view(call)->as.call.args;
    assert(saved.count == 2 && saved.items[0] == a && saved.items[1] == b);
    const ZyAstNode *empty_call = zy_build(arena, spec);
    assert(zy_ast_view(empty_call)->as.call.args.count == 0);
    assert(!zy_ast_view(empty_call)->as.call.args.items);
    zy_arena_destroy(arena);
    assert(!storage.live);

    arena = zy_test_arena(&storage);
    const ZyAstNode *module = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_MODULE, .span = zy_span(0, 0), .as.children = {NULL, 0}
    });
    assert(zy_ast_view(module)->as.children.count == 0);
    zy_arena_destroy(arena);
    assert(!storage.live);
}

static void zy_test_nested_blocks(void)
{
    const char source[] = "use m\nfunc f(a, b):\n    cycle i within a:\n"
                          "        emit -i\n        skip\n        stop\n";
    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    const ZyAstNode *use = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_USE, .span = zy_span(0, 5), .as.module_name = zy_span(4, 5)
    });
    const ZyAstNode *params[] = {
        zy_leaf(arena, ZY_AST_NAME, 13, 14), zy_leaf(arena, ZY_AST_NAME, 16, 17)
    };
    const ZyAstNode *items = zy_leaf(arena, ZY_AST_NAME, 39, 40);
    const ZyAstNode *i = zy_leaf(arena, ZY_AST_NAME, 56, 57);
    const ZyAstNode *neg = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_UNARY, .span = zy_span(55, 57), .as.unary = {zy_span(55, 56), i}
    });
    const ZyAstNode *emit = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_EMIT, .span = zy_span(50, 57), .as.single.expr = neg
    });
    const ZyAstNode *loop[] = {
        emit, zy_leaf(arena, ZY_AST_SKIP, 66, 70), zy_leaf(arena, ZY_AST_STOP, 79, 83)
    };
    const ZyAstNode *block = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_BLOCK, .span = zy_span(50, 83), .as.children = {loop, 3}
    });
    const ZyAstNode *cycle = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_CYCLE, .span = zy_span(24, 83),
        .as.cycle = {zy_span(30, 31), items, block}
    });
    const ZyAstNode *body = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_BLOCK, .span = zy_span(24, 83), .as.children = {&cycle, 1}
    });
    const ZyAstNode *func = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_FUNC, .span = zy_span(6, 83),
        .as.func = {zy_span(11, 12), {params, 2}, body}
    });
    const ZyAstNode *top[] = {use, func};
    const ZyAstNode *module = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_MODULE, .span = zy_span(0, sizeof(source) - 1),
        .as.children = {top, 2}
    });
    params[0] = NULL;
    loop[0] = NULL;
    ZyAstList statements = zy_ast_view(module)->as.children;
    assert(statements.count == 2 && statements.items[0] == use && statements.items[1] == func);
    zy_text(source, zy_ast_view(statements.items[0])->as.module_name, "m");
    const ZyAstSpec *fn = zy_ast_view(statements.items[1]);
    zy_text(source, fn->as.func.name, "f");
    assert(fn->as.func.params.count == 2 && fn->as.func.body == body);
    zy_text(source, zy_ast_view(fn->as.func.params.items[0])->span, "a");
    zy_text(source, zy_ast_view(fn->as.func.params.items[1])->span, "b");
    const ZyAstSpec *iteration = zy_ast_view(zy_ast_view(body)->as.children.items[0]);
    zy_text(source, iteration->as.cycle.name, "i");
    assert(iteration->as.cycle.source == items && iteration->as.cycle.body == block);
    ZyAstList stmts = zy_ast_view(block)->as.children;
    assert(stmts.count == 3 && zy_ast_view(stmts.items[0])->as.single.expr == neg);
    assert(zy_ast_view(stmts.items[1])->kind == ZY_AST_SKIP);
    assert(zy_ast_view(stmts.items[2])->kind == ZY_AST_STOP);
    zy_text(source, zy_ast_view(neg)->as.unary.op, "-");
    assert(zy_ast_view(neg)->as.unary.operand == i);
    zy_arena_destroy(arena);
    assert(!storage.live);
}

static void zy_test_give(void)
{
    const char source[] = "func add(a, b):\n    give a + b\n";
    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    const ZyAstNode *params[] = {
        zy_leaf(arena, ZY_AST_NAME, 9, 10), zy_leaf(arena, ZY_AST_NAME, 12, 13)
    };
    const ZyAstNode *a = zy_leaf(arena, ZY_AST_NAME, 25, 26);
    const ZyAstNode *b = zy_leaf(arena, ZY_AST_NAME, 29, 30);
    const ZyAstNode *sum = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_BINARY, .span = zy_span(25, 30),
        .as.binary = {.op = zy_span(27, 28), .left = a, .right = b}
    });
    const ZyAstNode *give = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_GIVE, .span = zy_span(20, 30), .as.single.expr = sum
    });
    const ZyAstNode *body = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_BLOCK, .span = zy_span(20, 30), .as.children = {&give, 1}
    });
    const ZyAstNode *func = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_FUNC, .span = zy_span(0, 30),
        .as.func = {zy_span(5, 8), {params, 2}, body}
    });

    ZyAstList statements = zy_ast_view(zy_ast_view(func)->as.func.body)->as.children;
    assert(statements.count == 1 && statements.items[0] == give);
    const ZyAstSpec *result = zy_ast_view(statements.items[0]);
    assert(result->kind == ZY_AST_GIVE && result->as.single.expr == sum);
    zy_text(source, result->span, "give a + b");
    zy_text(source, zy_ast_view(result->as.single.expr)->span, "a + b");

    storage.fail = true;
    const ZyAstNode *out = give;
    assert(zy_ast_make(arena, result, &out) == ZY_AST_OOM && !out);
    assert(zy_ast_view(give)->as.single.expr == sum);
    zy_arena_destroy(arena);
    assert(!storage.live);
}

static void zy_test_membership(void)
{
    const char source[] = "x not   within items";
    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    const ZyAstNode *x = zy_leaf(arena, ZY_AST_NAME, 0, 1);
    const ZyAstNode *items = zy_leaf(arena, ZY_AST_NAME, 15, 20);
    const ZyAstNode *test = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_BINARY, .span = zy_span(0, 20),
        .as.binary = {zy_span(2, 14), x, items, ZY_AST_OP_NOT_WITHIN}
    });
    const ZyAstSpec *expr = zy_ast_view(test);
    assert(expr->as.binary.code == ZY_AST_OP_NOT_WITHIN);
    zy_text(source, expr->as.binary.op, "not   within");
    zy_arena_destroy(arena);
    assert(!storage.live);
}

static void zy_test_bad_input(void)
{
    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    ZyAstArena *other = zy_test_arena(&storage);
    const ZyAstNode *foreign = zy_leaf(other, ZY_AST_NAME, 0, 1);
    const ZyAstNode *name = zy_leaf(arena, ZY_AST_NAME, 0, 1);
    const ZyAstNode *literal = zy_leaf(arena, ZY_AST_LITERAL, 4, 5);
    const ZyAstNode *block = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_BLOCK, .span = zy_span(10, 10), .as.children = {NULL, 0}
    });
    const ZyAstNode *stop = zy_leaf(arena, ZY_AST_STOP, 8, 11);
    const ZyAstNode *args[] = {name, NULL};
    ZySpan all = zy_span(0, 10), op = zy_span(2, 3);
    const ZyAstNode *give = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_GIVE, .span = all, .as.single.expr = literal
    });
    /* A top-level give is a context error for the semantic analyzer. */
    const ZyAstNode *module = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_MODULE, .span = all, .as.children = {&give, 1}
    });
    assert(zy_ast_view(module)->as.children.items[0] == give);
    ZyAstSpec invalid[] = {
        {.kind = (ZyAstKind)99, .span = all},
        {.kind = ZY_AST_NAME, .span = zy_span(1, 1)},
        {.kind = ZY_AST_EXPR_STMT, .span = {8, 0, 1}, .as.single.expr = name},
        {.kind = ZY_AST_LITERAL, .span = zy_span(6, 2)},
        {.kind = ZY_AST_STOP, .span = zy_span(8, 7)},
        {.kind = ZY_AST_SKIP, .span = zy_span(2, 2)},
        {.kind = ZY_AST_UNARY, .span = all, .as.unary = {op, NULL}},
        {.kind = ZY_AST_UNARY, .span = all, .as.unary = {zy_span(3, 3), name}},
        {.kind = ZY_AST_BINARY, .span = all, .as.binary = {op, name, NULL, 0}},
        {.kind = ZY_AST_BINARY, .span = all, .as.binary = {op, foreign, literal, 0}},
        {.kind = ZY_AST_BINARY, .span = all, .as.binary = {op, name, literal, (ZyAstBinaryOp)99}},
        {.kind = ZY_AST_BINARY, .span = all, .as.binary = {{8, 2, 3}, name, literal, 0}},
        {.kind = ZY_AST_ASSIGN, .span = all, .as.assign = {literal, name}},
        {.kind = ZY_AST_ASSIGN, .span = all, .as.assign = {name, block}},
        {.kind = ZY_AST_EXPR_STMT, .span = zy_span(1, 5), .as.single.expr = name},
        {.kind = ZY_AST_EMIT, .span = all, .as.single.expr = NULL},
        {.kind = ZY_AST_GIVE, .span = all, .as.single.expr = NULL},
        {.kind = ZY_AST_GIVE, .span = all, .as.single.expr = block},
        {.kind = ZY_AST_GIVE, .span = all, .as.single.expr = foreign},
        {.kind = ZY_AST_GIVE, .span = zy_span(0, 4), .as.single.expr = literal},
        {.kind = ZY_AST_EMIT, .span = all, .as.single.expr = give},
        {.kind = ZY_AST_CALL, .span = all, .as.call = {NULL, {NULL, 0}}},
        {.kind = ZY_AST_CALL, .span = all, .as.call = {name, {NULL, 1}}},
        {.kind = ZY_AST_CALL, .span = all, .as.call = {name, {args, 2}}},
        {.kind = ZY_AST_CALL, .span = all, .as.call = {name, {&foreign, 1}}},
        {.kind = ZY_AST_CALL, .span = all, .as.call = {name, {args, SIZE_MAX}}},
        {.kind = ZY_AST_BLOCK, .span = all, .as.children = {&name, 1}},
        {.kind = ZY_AST_MODULE, .span = all, .as.children = {&block, 1}},
        {.kind = ZY_AST_MODULE, .span = all, .as.children = {&stop, 1}},
        {.kind = ZY_AST_MODULE, .span = {8, 0, 11}, .as.children = {&stop, 1}},
        {.kind = ZY_AST_MODULE, .span = zy_span(1, 5), .as.children = {NULL, 0}},
        {.kind = ZY_AST_USE, .span = zy_span(0, 2), .as.module_name = op},
        {.kind = ZY_AST_CYCLE, .span = all, .as.cycle = {zy_span(4, 3), name, block}},
        {.kind = ZY_AST_CYCLE, .span = all, .as.cycle = {op, NULL, block}},
        {.kind = ZY_AST_CYCLE, .span = all, .as.cycle = {op, name, literal}},
        {.kind = ZY_AST_FUNC, .span = all, .as.func = {zy_span(9, 11), {NULL, 0}, block}},
        {.kind = ZY_AST_FUNC, .span = all, .as.func = {op, {&literal, 1}, block}},
        {.kind = ZY_AST_FUNC, .span = all, .as.func = {op, {NULL, 0}, NULL}}
    };
    size_t before = storage.live;
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        const ZyAstNode *out = name;
        assert(zy_ast_make(arena, &invalid[i], &out) == ZY_AST_BAD_INPUT);
        assert(!out && storage.live == before);
    }
    const ZyAstNode *out = name;
    ZyAstSpec leaf = {.kind = ZY_AST_NAME, .span = all};
    assert(zy_ast_make(NULL, &leaf, &out) == ZY_AST_BAD_INPUT && !out);
    out = name;
    assert(zy_ast_make(arena, NULL, &out) == ZY_AST_BAD_INPUT && !out);
    assert(zy_ast_make(arena, &leaf, NULL) == ZY_AST_BAD_INPUT);
    assert(!zy_ast_view(NULL));
    zy_arena_destroy(other);
    zy_arena_destroy(arena);
    assert(!storage.live);
}

static void zy_test_oom(void)
{
    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    const ZyAstNode *stop = zy_leaf(arena, ZY_AST_STOP, 0, 4);
    ZyAstSpec module = {
        .kind = ZY_AST_MODULE, .span = zy_span(0, 4), .as.children = {&stop, 1}
    };
    storage.fail = true;
    const ZyAstNode *out = stop;
    assert(zy_ast_make(arena, &module, &out) == ZY_AST_OOM);
    assert(!out && zy_ast_view(stop)->kind == ZY_AST_STOP);
    zy_arena_destroy(arena);
    assert(!storage.live);
}

int main(void)
{
    zy_test_module();
    zy_test_lists();
    zy_test_nested_blocks();
    zy_test_give();
    zy_test_membership();
    zy_test_bad_input();
    zy_test_oom();
    puts("OK: AST structure, spans, copied lists, nested blocks, give, not within, bad input, OOM");
    return 0;
}
