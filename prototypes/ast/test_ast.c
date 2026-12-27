#include "zyron/source_span.h"
#include "ast.h"

#ifdef ZY_AST_WITH_LEXER
#include "lexer/lexer.h"
#endif
#ifdef ZY_AST_WITH_TYPES
#include "zyron/type.h"
#endif

/* Run the same checks when the project is built with -DNDEBUG. */
#undef NDEBUG
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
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

static ZySourceSpan zy_span(size_t begin, size_t end)
{
    return (ZySourceSpan){7, begin, end};
}

static void zy_text(const char *source, ZySourceSpan span, const char *expected)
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

static void zy_test_source_span(void)
{
    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    ZySourceSpan input = {.file_id = UINT32_MAX, .begin = SIZE_MAX - 3, .end = SIZE_MAX};
    const ZyAstNode *name = zy_build(arena, (ZyAstSpec){.kind = ZY_AST_NAME, .span = input});
    ZySourceSpan result = zy_ast_view(name)->span;
    assert(result.file_id == input.file_id && result.begin == input.begin && result.end == input.end);
    zy_arena_destroy(arena);
    assert(!storage.live);
}

#ifdef ZY_AST_WITH_LEXER
static void zy_test_lexer_spans(void)
{
    const char text[] = "seal rate = 1.25";
    ZySource source = {text, sizeof(text) - 1, 7};
    ZyTokenStream *tokens = NULL;
    assert(zy_tokens_open(source, &tokens) == ZY_LEX_READY);
    ZyToken seal = zy_tokens_advance(tokens);
    ZyToken name = zy_tokens_advance(tokens);
    ZyToken equal = zy_tokens_advance(tokens);
    ZyToken real = zy_tokens_advance(tokens);
    assert(seal.code == ZY_KW_SEAL && name.kind == ZY_T_NAME);
    assert(equal.code == ZY_OP_ASSIGN && real.kind == ZY_T_REAL);
    assert(zy_tokens_advance(tokens).kind == ZY_T_NEWLINE);
    ZyToken eof = zy_tokens_advance(tokens);
    assert(eof.kind == ZY_T_EOF && eof.span.begin == source.length);
    zy_tokens_close(tokens);

    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    const ZyAstNode *target = zy_build(arena, (ZyAstSpec){.kind = ZY_AST_NAME, .span = name.span});
    const ZyAstNode *value = zy_build(arena, (ZyAstSpec){.kind = ZY_AST_LITERAL, .span = real.span});
    const ZyAstNode *binding = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_ASSIGN, .span = {seal.span.file_id, seal.span.begin, real.span.end},
        .as.assign = {.target = target, .value = value, .is_sealed = true}
    });
    zy_text(text, zy_ast_view(binding)->span, text);
    zy_text(text, zy_ast_view(target)->span, "rate");
    zy_text(text, zy_ast_view(value)->span, "1.25");
    /* A synthetic EOF span is empty and cannot be used for an identifier. */
    ZyAstSpec invalid = {.kind = ZY_AST_NAME, .span = eof.span};
    const ZyAstNode *out = target;
    assert(zy_ast_make(arena, &invalid, &out) == ZY_AST_BAD_INPUT && !out);
    zy_arena_destroy(arena);
    assert(!storage.live);
}
#endif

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
        .kind = ZY_AST_ASSIGN, .span = zy_span(0, 11),
        .as.assign = {.target = target, .value = value}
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
    assert(!first->as.assign.is_sealed);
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

static void zy_test_list_literals(void)
{
    const char source[] = "[[], f(x), [1, y]][0]";
    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    const ZyAstNode *empty = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_LIST, .span = zy_span(1, 3)
    });
    assert(!zy_ast_view(empty)->as.children.items && !zy_ast_view(empty)->as.children.count);
    const ZyAstNode *f = zy_leaf(arena, ZY_AST_NAME, 5, 6);
    const ZyAstNode *x = zy_leaf(arena, ZY_AST_NAME, 7, 8);
    const ZyAstNode *call = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_CALL, .span = zy_span(5, 9), .as.call = {f, {&x, 1}}
    });
    const ZyAstNode *pair[] = {
        zy_leaf(arena, ZY_AST_LITERAL, 12, 13), zy_leaf(arena, ZY_AST_NAME, 15, 16)
    };
    const ZyAstNode *nested = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_LIST, .span = zy_span(11, 17), .as.children = {pair, 2}
    });
    const ZyAstNode *items[] = {empty, call, nested};
    ZyAstSpec list = {.kind = ZY_AST_LIST, .span = zy_span(0, 18), .as.children = {items, 3}};
    const ZyAstNode *outer = zy_build(arena, list);
    const ZyAstNode *index = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_INDEX, .span = zy_span(0, 21),
        .as.index = {outer, zy_leaf(arena, ZY_AST_LITERAL, 19, 20)}
    });
    assert(zy_ast_view(index)->as.index.object == outer);
    ZyAstList saved = zy_ast_view(outer)->as.children;
    assert(saved.count == 3 && saved.items != items);
    items[1] = NULL;
    pair[0] = NULL;
    assert(saved.items[0] == empty && saved.items[1] == call && saved.items[2] == nested);
    zy_text(source, zy_ast_view(saved.items[0])->span, "[]");
    zy_text(source, zy_ast_view(saved.items[1])->span, "f(x)");
    ZyAstList inner = zy_ast_view(saved.items[2])->as.children;
    assert(inner.count == 2);
    zy_text(source, zy_ast_view(inner.items[0])->span, "1");
    zy_text(source, zy_ast_view(inner.items[1])->span, "y");

    const ZyAstNode *out = outer;
    ZyAstSpec as_statement = {
        .kind = ZY_AST_BLOCK, .span = list.span, .as.children = {&outer, 1}
    };
    assert(zy_ast_make(arena, &as_statement, &out) == ZY_AST_BAD_INPUT && !out);
    ZyAstSpec as_target = {
        .kind = ZY_AST_ASSIGN, .span = zy_span(0, 21),
        .as.assign = {.target = outer, .value = zy_ast_view(index)->as.index.index}
    };
    assert(zy_ast_make(arena, &as_target, &out) == ZY_AST_BAD_INPUT && !out);
    assert(zy_ast_make(arena, &list, &out) == ZY_AST_BAD_INPUT && !out);
    items[1] = empty; /* overlapping spans */
    assert(zy_ast_make(arena, &list, &out) == ZY_AST_BAD_INPUT && !out);
    items[0] = call; /* reversed order */
    assert(zy_ast_make(arena, &list, &out) == ZY_AST_BAD_INPUT && !out);
    list.as.children = saved;
    storage.fail = true;
    assert(zy_ast_make(arena, &list, &out) == ZY_AST_OOM && !out);
    assert(zy_ast_view(outer)->as.children.items[1] == call);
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
        .as.func = {.name = zy_span(11, 12), .params = {params, 2}, .body = body}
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
    assert(!fn->as.func.is_async);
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
        .as.func = {.name = zy_span(5, 8), .params = {params, 2}, .body = body}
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

static const ZyAstNode *zy_block(ZyAstArena *arena, const ZyAstNode *statement)
{
    return zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_BLOCK, .span = zy_ast_view(statement)->span,
        .as.children = {&statement, 1}
    });
}

static const ZyAstNode *zy_null_block(ZyAstArena *arena, size_t begin)
{
    return zy_block(arena, zy_leaf(arena, ZY_AST_NULL, begin, begin + 4));
}

static void zy_test_async_func(void)
{
    const char source[] = "async func load(x: whole):\n    give await f() + x";
    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    const ZyAstNode *param = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_NAME, .span = zy_span(16, 17), .as.name.type_name = zy_span(19, 24)
    });
    const ZyAstNode *call = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_CALL, .span = zy_span(42, 45),
        .as.call.callee = zy_leaf(arena, ZY_AST_NAME, 42, 43)
    });
    const ZyAstNode *awaited = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_UNARY, .span = zy_span(36, 45), .as.unary = {zy_span(36, 41), call}
    });
    const ZyAstNode *sum = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_BINARY, .span = zy_span(36, 49),
        .as.binary = {.op = zy_span(46, 47), .left = awaited,
                      .right = zy_leaf(arena, ZY_AST_NAME, 48, 49)}
    });
    const ZyAstNode *give = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_GIVE, .span = zy_span(31, 49), .as.single.expr = sum
    });
    ZyAstSpec spec = {
        .kind = ZY_AST_FUNC, .span = zy_span(0, sizeof(source) - 1),
        .as.func = {.name = zy_span(11, 15), .params = {&param, 1},
                    .body = zy_block(arena, give), .is_async = true}
    };
    const ZyAstNode *node = NULL;
    assert(zy_ast_make(arena, &spec, &node) == ZY_AST_OK);
    spec.as.func.is_async = false;
    const ZyAstSpec *fn = zy_ast_view(node);
    assert(fn->kind == ZY_AST_FUNC && fn->as.func.is_async);
    zy_text(source, fn->span, source);
    zy_text(source, fn->as.func.name, "load");
    assert(fn->as.func.params.count == 1 && fn->as.func.params.items[0] == param);
    zy_text(source, zy_ast_view(fn->as.func.params.items[0])->as.name.type_name, "whole");
    assert(zy_ast_view(fn->as.func.body)->as.children.items[0] == give);
    const ZyAstSpec *expr = zy_ast_view(zy_ast_view(give)->as.single.expr);
    assert(expr->kind == ZY_AST_BINARY);
    const ZyAstSpec *left = zy_ast_view(expr->as.binary.left);
    zy_text(source, expr->as.binary.op, "+");
    zy_text(source, zy_ast_view(expr->as.binary.right)->span, "x");
    assert(left->kind == ZY_AST_UNARY && left->as.unary.operand == call);
    zy_text(source, left->span, "await f()");
    zy_text(source, left->as.unary.op, "await");
    zy_text(source, zy_ast_view(call)->span, "f()");

    spec.as.func.is_async = true;
    spec.as.func.body = call;
    assert(zy_ast_make(arena, &spec, &node) == ZY_AST_BAD_INPUT && !node);
    storage.fail = true;
    assert(zy_ast_make(arena, fn, &node) == ZY_AST_OOM && !node);
    zy_arena_destroy(arena);
    assert(!storage.live);
}

#ifdef ZY_AST_WITH_LEXER
static void zy_test_lexer_annotations(void)
{
    const char text[] = "x: whole = 5\nfunc f(n: whole):\n    null\n";
    ZySource source = {text, sizeof(text) - 1, 7};
    ZyTokenStream *tokens = NULL;
    assert(zy_tokens_open(source, &tokens) == ZY_LEX_READY);
    ZyToken x = zy_tokens_advance(tokens);
    assert(zy_tokens_advance(tokens).code == ZY_D_COLON);
    ZyToken assigned_type = zy_tokens_advance(tokens);
    assert(zy_tokens_advance(tokens).code == ZY_OP_ASSIGN);
    ZyToken five = zy_tokens_advance(tokens);
    assert(assigned_type.kind == ZY_T_NAME && five.kind == ZY_T_WHOLE);
    assert(zy_tokens_advance(tokens).kind == ZY_T_NEWLINE);
    ZyToken func = zy_tokens_advance(tokens);
    ZyToken f = zy_tokens_advance(tokens);
    assert(zy_tokens_advance(tokens).code == ZY_D_LPAREN);
    ZyToken n = zy_tokens_advance(tokens);
    assert(zy_tokens_advance(tokens).code == ZY_D_COLON);
    ZyToken param_type = zy_tokens_advance(tokens);
    assert(zy_tokens_advance(tokens).code == ZY_D_RPAREN);
    assert(zy_tokens_advance(tokens).code == ZY_D_COLON);
    assert(zy_tokens_advance(tokens).kind == ZY_T_NEWLINE);
    assert(zy_tokens_advance(tokens).kind == ZY_T_INDENT);
    ZyToken noop = zy_tokens_advance(tokens);
    assert(noop.code == ZY_KW_NULL);
    zy_tokens_close(tokens);

    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    const ZyAstNode *target = zy_build(arena, (ZyAstSpec){.kind = ZY_AST_NAME, .span = x.span});
    const ZyAstNode *value = zy_build(arena, (ZyAstSpec){.kind = ZY_AST_LITERAL, .span = five.span});
    const ZyAstNode *assign = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_ASSIGN, .span = zy_span(x.span.begin, five.span.end),
        .as.assign = {.target = target, .value = value, .type_name = assigned_type.span}
    });
    const ZyAstNode *param = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_NAME, .span = n.span, .as.name.type_name = param_type.span
    });
    const ZyAstNode *body = zy_null_block(arena, noop.span.begin);
    const ZyAstNode *function = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_FUNC, .span = zy_span(func.span.begin, noop.span.end),
        .as.func = {.name = f.span, .params = {&param, 1}, .body = body}
    });
    const ZyAstSpec *first = zy_ast_view(zy_ast_view(function)->as.func.params.items[0]);
    zy_text(text, zy_ast_view(assign)->span, "x: whole = 5");
    zy_text(text, first->span, "n");
    ZySourceSpan types[] = {zy_ast_view(assign)->as.assign.type_name, first->as.name.type_name};
    for (size_t i = 0; i < 2; ++i) {
        zy_text(text, types[i], "whole");
#ifdef ZY_AST_WITH_TYPES
        ZyType type;
        assert(zy_type_from_name(text + types[i].begin, types[i].end - types[i].begin, &type));
        assert(type == ZY_TYPE_WHOLE && zy_type_check(type, ZY_TYPE_WHOLE) == ZY_CHECK_ACCEPT);
        assert(zy_type_check(type, ZY_TYPE_REAL) == ZY_CHECK_REJECT);
#endif
    }
    zy_arena_destroy(arena);
    assert(!storage.live);
}
#endif

static void zy_test_blueprint(void)
{
    const char source[] = "blueprint Dog(Animal, Pet):\n"
                          "    func speak(this):\n"
                          "        give this.sound\n";
    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    const ZyAstNode *bases[] = {
        zy_leaf(arena, ZY_AST_NAME, 14, 20), zy_leaf(arena, ZY_AST_NAME, 22, 25)
    };
    const ZyAstNode *param = zy_leaf(arena, ZY_AST_NAME, 43, 47);
    const ZyAstNode *receiver = zy_leaf(arena, ZY_AST_NAME, 63, 67);
    const ZyAstNode *sound = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_MEMBER, .span = zy_span(63, 73),
        .as.member = {receiver, zy_span(68, 73)}
    });
    const ZyAstNode *give = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_GIVE, .span = zy_span(58, 73), .as.single.expr = sound
    });
    const ZyAstNode *method = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_FUNC, .span = zy_span(32, 73),
        .as.func = {.name = zy_span(37, 42), .params = {&param, 1}, .body = zy_block(arena, give)}
    });
    const ZyAstNode *dog = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_BLUEPRINT, .span = zy_span(0, 73),
        .as.blueprint = {.name = zy_span(10, 13), .bases = {bases, 2},
                         .body = zy_block(arena, method)}
    });
    bases[0] = NULL;
    const ZyAstNode *module = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_MODULE, .span = zy_span(0, sizeof(source) - 1), .as.children = {&dog, 1}
    });
    const ZyAstSpec *decl = zy_ast_view(zy_ast_view(module)->as.children.items[0]);
    zy_text(source, decl->as.blueprint.name, "Dog");
    assert(!decl->as.blueprint.meta);
    ZyAstList saved = decl->as.blueprint.bases;
    assert(saved.count == 2);
    zy_text(source, zy_ast_view(saved.items[0])->span, "Animal");
    zy_text(source, zy_ast_view(saved.items[1])->span, "Pet");
    assert(zy_ast_view(decl->as.blueprint.body)->as.children.items[0] == method);
    zy_text(source, zy_ast_view(method)->as.func.name, "speak");
    zy_text(source, zy_ast_view(zy_ast_view(method)->as.func.params.items[0])->span, "this");
    zy_text(source, zy_ast_view(sound)->span, "this.sound");

    const char plain[] = "blueprint Empty:\n    null\n";
    const ZyAstNode *empty = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_BLUEPRINT, .span = zy_span(0, 25),
        .as.blueprint = {.name = zy_span(10, 15), .body = zy_null_block(arena, 21)}
    });
    zy_text(plain, zy_ast_view(empty)->as.blueprint.name, "Empty");
    assert(!zy_ast_view(empty)->as.blueprint.bases.count);
    assert(!zy_ast_view(empty)->as.blueprint.meta);
    zy_arena_destroy(arena);
    assert(!storage.live);
}

static void zy_test_blueprint_meta(void)
{
    const char source[] = "blueprint User(meta=Meta):\n    null\n";
    const char derived[] = "blueprint Student(User, meta=Audit):\n    level = 1\n";
    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    ZyAstArena *other = zy_test_arena(&storage);
    const ZyAstNode *meta = zy_leaf(arena, ZY_AST_NAME, 20, 24);
    ZyAstSpec spec = {
        .kind = ZY_AST_BLUEPRINT, .span = zy_span(0, 35),
        .as.blueprint = {.name = zy_span(10, 14), .body = zy_null_block(arena, 31), .meta = meta}
    };
    const ZyAstNode *user = zy_build(arena, spec);
    const ZyAstSpec *plain = zy_ast_view(user);
    assert(!plain->as.blueprint.bases.count && plain->as.blueprint.meta == meta);
    zy_text(source, zy_ast_view(plain->as.blueprint.meta)->span, "Meta");

    const ZyAstNode *base = zy_leaf(arena, ZY_AST_NAME, 18, 22);
    const ZyAstNode *audit = zy_leaf(arena, ZY_AST_NAME, 29, 34);
    const ZyAstNode *field = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_ASSIGN, .span = zy_span(41, 50),
        .as.assign = {.target = zy_leaf(arena, ZY_AST_NAME, 41, 46),
                      .value = zy_leaf(arena, ZY_AST_LITERAL, 49, 50)}
    });
    ZyAstSpec child = {
        .kind = ZY_AST_BLUEPRINT, .span = zy_span(0, 50),
        .as.blueprint = {.name = zy_span(10, 17), .bases = {&base, 1},
                         .body = zy_block(arena, field), .meta = audit}
    };
    const ZyAstNode *student = zy_build(arena, child);
    const ZyAstSpec *decl = zy_ast_view(student);
    assert(decl->as.blueprint.bases.count == 1);
    zy_text(derived, zy_ast_view(decl->as.blueprint.bases.items[0])->span, "User");
    zy_text(derived, zy_ast_view(decl->as.blueprint.meta)->span, "Audit");
    assert(zy_ast_view(decl->as.blueprint.body)->as.children.items[0] == field);
    zy_text(derived, zy_ast_view(field)->span, "level = 1");

    const ZyAstNode *invalid[] = {
        zy_leaf(arena, ZY_AST_LITERAL, 20, 24), zy_leaf(other, ZY_AST_NAME, 20, 24),
        zy_leaf(arena, ZY_AST_NAME, 10, 14), zy_leaf(arena, ZY_AST_NAME, 30, 32),
        zy_leaf(arena, ZY_AST_NAME, 36, 40),
        zy_build(arena, (ZyAstSpec){.kind = ZY_AST_NAME, .span = {8, 20, 24}}),
        zy_build(arena, (ZyAstSpec){.kind = ZY_AST_NAME, .span = zy_span(20, 24),
                                    .as.name.type_name = zy_span(26, 29)})
    };
    const ZyAstNode *early = zy_leaf(arena, ZY_AST_NAME, 10, 17);
    const ZyAstNode *late = zy_leaf(arena, ZY_AST_NAME, 35, 38);
    size_t before = storage.live;
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        const ZyAstNode *out = user;
        spec.as.blueprint.meta = invalid[i];
        assert(zy_ast_make(arena, &spec, &out) == ZY_AST_BAD_INPUT && !out);
    }
    const ZyAstNode *out = user;
    child.as.blueprint.meta = base;
    assert(zy_ast_make(arena, &child, &out) == ZY_AST_BAD_INPUT && !out);
    child.as.blueprint.meta = audit;
    base = early;
    assert(zy_ast_make(arena, &child, &out) == ZY_AST_BAD_INPUT && !out);
    base = late;
    assert(zy_ast_make(arena, &child, &out) == ZY_AST_BAD_INPUT && !out);
    assert(storage.live == before);
    zy_text(derived, zy_ast_view(decl->as.blueprint.bases.items[0])->span, "User");

    storage.fail = true;
    out = student;
    assert(zy_ast_make(arena, decl, &out) == ZY_AST_OOM && !out);
    assert(decl->as.blueprint.meta == audit && plain->as.blueprint.meta == meta);
    zy_arena_destroy(other);
    zy_arena_destroy(arena);
    assert(!storage.live);
}

static void zy_test_branches(void)
{
    const char source[] = "when a:\n    null\nmaybe b:\n    null\nmaybe c:\n    null\n"
                          "else:\n    until done:\n        null\n";
    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    const ZyAstNode *a = zy_leaf(arena, ZY_AST_NAME, 5, 6);
    const ZyAstNode *body = zy_null_block(arena, 12);
    const ZyAstNode *b = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_WHEN, .span = zy_span(17, 34),
        .as.when = {.condition = zy_leaf(arena, ZY_AST_NAME, 23, 24),
                    .body = zy_null_block(arena, 30)}
    });
    const ZyAstNode *c = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_WHEN, .span = zy_span(35, 52),
        .as.when = {.condition = zy_leaf(arena, ZY_AST_NAME, 41, 42),
                    .body = zy_null_block(arena, 48)}
    });
    const ZyAstNode *done = zy_leaf(arena, ZY_AST_NAME, 69, 73);
    const ZyAstNode *noop = zy_leaf(arena, ZY_AST_NULL, 83, 87);
    const ZyAstNode *loop = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_UNTIL, .span = zy_span(63, 87),
        .as.until = {done, zy_block(arena, noop)}
    });
    const ZyAstNode *branches[] = {b, c};
    const ZyAstNode *when = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_WHEN, .span = zy_span(0, 87),
        .as.when = {.condition = a, .body = body, .maybe = {branches, 2},
                    .else_body = zy_block(arena, loop)}
    });
    branches[0] = NULL;
    const ZyAstNode *module = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_MODULE, .span = zy_span(0, sizeof(source) - 1),
        .as.children = {&when, 1}
    });
    const ZyAstSpec *test = zy_ast_view(zy_ast_view(module)->as.children.items[0]);
    assert(test->as.when.condition == a && test->as.when.body == body);
    ZyAstList saved = test->as.when.maybe;
    assert(saved.count == 2 && saved.items[0] == b && saved.items[1] == c);
    zy_text(source, zy_ast_view(saved.items[0])->span, "maybe b:\n    null");
    zy_text(source, zy_ast_view(zy_ast_view(c)->as.when.condition)->span, "c");
    assert(!zy_ast_view(b)->as.when.maybe.count && !zy_ast_view(b)->as.when.else_body);
    assert(zy_ast_view(test->as.when.else_body)->as.children.items[0] == loop);
    assert(zy_ast_view(loop)->as.until.condition == done);
    assert(zy_ast_view(zy_ast_view(loop)->as.until.body)->as.children.items[0] == noop);
    zy_text(source, zy_ast_view(noop)->span, "null");

    storage.fail = true;
    const ZyAstNode *out = when;
    assert(zy_ast_make(arena, test, &out) == ZY_AST_OOM && !out);
    assert(zy_ast_view(when)->as.when.maybe.items[0] == b);
    zy_arena_destroy(arena);
    assert(!storage.live);
}

static void zy_test_nested_when(void)
{
    const char source[] = "when a:\n    when b:\n        null\n    else:\n        null\n"
                          "else:\n    null\n";
    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    const ZyAstNode *inner = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_WHEN, .span = zy_span(12, 55),
        .as.when = {.condition = zy_leaf(arena, ZY_AST_NAME, 17, 18),
                    .body = zy_null_block(arena, 28), .else_body = zy_null_block(arena, 51)}
    });
    const ZyAstNode *outer = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_WHEN, .span = zy_span(0, 70),
        .as.when = {.condition = zy_leaf(arena, ZY_AST_NAME, 5, 6),
                    .body = zy_block(arena, inner), .else_body = zy_null_block(arena, 66)}
    });
    const ZyAstSpec *test = zy_ast_view(outer);
    assert(!test->as.when.maybe.items && test->as.when.maybe.count == 0);
    assert(zy_ast_view(test->as.when.body)->as.children.items[0] == inner);
    ZySourceSpan first = zy_ast_view(zy_ast_view(inner)->as.when.else_body)->span;
    ZySourceSpan second = zy_ast_view(test->as.when.else_body)->span;
    assert(first.begin == 51 && second.begin == 66);
    zy_text(source, first, "null");
    zy_text(source, second, "null");
    zy_arena_destroy(arena);
    assert(!storage.live);
}

static void zy_test_attempt(void)
{
    const char source[] = "attempt:\n    trigger \"bad\"\nrescue:\n    null\nensure:\n    null\n";
    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    const ZyAstNode *message = zy_leaf(arena, ZY_AST_LITERAL, 21, 26);
    const ZyAstNode *trigger = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_TRIGGER, .span = zy_span(13, 26), .as.single.expr = message
    });
    const ZyAstNode *rescue = zy_null_block(arena, 39);
    const ZyAstNode *ensure = zy_null_block(arena, 56);
    ZyAstSpec spec = {.kind = ZY_AST_ATTEMPT, .span = zy_span(0, 60),
                      .as.attempt = {zy_block(arena, trigger), rescue, ensure}};
    const ZyAstNode *attempt = zy_build(arena, spec);
    const ZyAstNode *module = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_MODULE, .span = zy_span(0, sizeof(source) - 1),
        .as.children = {&attempt, 1}
    });
    const ZyAstSpec *stmt = zy_ast_view(zy_ast_view(module)->as.children.items[0]);
    assert(stmt->kind == ZY_AST_ATTEMPT);
    assert(zy_ast_view(stmt->as.attempt.body)->as.children.items[0] == trigger);
    assert(zy_ast_view(trigger)->as.single.expr == message);
    zy_text(source, zy_ast_view(message)->span, "\"bad\"");
    assert(stmt->as.attempt.rescue == rescue && stmt->as.attempt.ensure == ensure);
    zy_text(source, zy_ast_view(rescue)->span, "null");
    zy_text(source, zy_ast_view(ensure)->span, "null");

    storage.fail = true;
    const ZyAstNode *out = attempt;
    assert(zy_ast_make(arena, &spec, &out) == ZY_AST_OOM && !out);
    assert(zy_ast_view(attempt)->as.attempt.ensure == ensure);
    out = trigger;
    assert(zy_ast_make(arena, zy_ast_view(trigger), &out) == ZY_AST_OOM && !out);
    assert(zy_ast_view(trigger)->as.single.expr == message);
    zy_arena_destroy(arena);
    assert(!storage.live);
}

static void zy_test_nested_attempt(void)
{
    const char source[] = "attempt:\n    attempt:\n        trigger err\n"
                          "    ensure:\n        trigger cleanup()\nrescue:\n    null\n";
    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    const ZyAstNode *raised = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_TRIGGER, .span = zy_span(30, 41),
        .as.single.expr = zy_leaf(arena, ZY_AST_NAME, 38, 41)
    });
    const ZyAstNode *call = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_CALL, .span = zy_span(70, 79),
        .as.call.callee = zy_leaf(arena, ZY_AST_NAME, 70, 77)
    });
    const ZyAstNode *replacement = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_TRIGGER, .span = zy_span(62, 79), .as.single.expr = call
    });
    const ZyAstNode *ensure = zy_block(arena, replacement);
    const ZyAstNode *inner = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_ATTEMPT, .span = zy_span(13, 79),
        .as.attempt = {.body = zy_block(arena, raised), .ensure = ensure}
    });
    const ZyAstNode *rescue = zy_null_block(arena, 92);
    const ZyAstNode *outer = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_ATTEMPT, .span = zy_span(0, 96),
        .as.attempt = {.body = zy_block(arena, inner), .rescue = rescue}
    });
    const ZyAstSpec *first = zy_ast_view(outer);
    const ZyAstSpec *second = zy_ast_view(zy_ast_view(first->as.attempt.body)->as.children.items[0]);
    assert(first->as.attempt.rescue == rescue && !first->as.attempt.ensure);
    assert(!second->as.attempt.rescue && second->as.attempt.ensure == ensure);
    const ZyAstSpec *cleanup = zy_ast_view(second->as.attempt.ensure);
    const ZyAstSpec *stmt = zy_ast_view(cleanup->as.children.items[0]);
    assert(stmt->kind == ZY_AST_TRIGGER && stmt->as.single.expr == call);
    zy_text(source, zy_ast_view(call)->span, "cleanup()");
    zy_arena_destroy(arena);
    assert(!storage.live);
}

static void zy_test_ensure_context(void)
{
    /* The semantic analyzer diagnoses control transfers out of ensure. */
    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    const ZyAstNode *body = zy_null_block(arena, 13);
    const ZyAstNode *statements[] = {
        zy_build(arena, (ZyAstSpec){
            .kind = ZY_AST_GIVE, .span = zy_span(30, 36),
            .as.single.expr = zy_leaf(arena, ZY_AST_LITERAL, 35, 36)
        }),
        zy_leaf(arena, ZY_AST_STOP, 30, 34),
        zy_leaf(arena, ZY_AST_SKIP, 30, 34)
    };
    for (size_t i = 0; i < sizeof(statements) / sizeof(statements[0]); ++i) {
        const ZyAstNode *ensure = zy_block(arena, statements[i]);
        const ZyAstNode *attempt = zy_build(arena, (ZyAstSpec){
            .kind = ZY_AST_ATTEMPT, .span = zy_span(0, zy_ast_view(ensure)->span.end),
            .as.attempt = {.body = body, .ensure = ensure}
        });
        assert(zy_ast_view(attempt)->as.attempt.ensure == ensure);
    }
    zy_arena_destroy(arena);
    assert(!storage.live);
}

static void zy_test_annotations(void)
{
    const char source[] = "seal x: real = 7\nfunc f(a: whole, b, c: Missing):\n    null\n";
    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    const ZyAstNode *x = zy_leaf(arena, ZY_AST_NAME, 5, 6);
    const ZyAstNode *seven = zy_leaf(arena, ZY_AST_LITERAL, 15, 16);
    ZyAstSpec assign = {
        .kind = ZY_AST_ASSIGN, .span = zy_span(0, 16),
        .as.assign = {.target = x, .value = seven, .is_sealed = true, .type_name = zy_span(8, 12)}
    };
    const ZyAstSpec *sealed = zy_ast_view(zy_build(arena, assign));
    assign.span.begin = 5;
    assign.as.assign.is_sealed = false;
    const ZyAstSpec *plain = zy_ast_view(zy_build(arena, assign));
    assert(sealed->as.assign.is_sealed && !plain->as.assign.is_sealed);
    zy_text(source, zy_ast_view(sealed->as.assign.target)->span, "x");
    zy_text(source, sealed->as.assign.type_name, "real");
    zy_text(source, plain->as.assign.type_name, "real");

    ZyAstSpec a = {.kind = ZY_AST_NAME, .span = zy_span(24, 25),
                   .as.name.type_name = zy_span(27, 32)};
    const ZyAstNode *params[] = {
        zy_build(arena, a), zy_leaf(arena, ZY_AST_NAME, 34, 35),
        zy_build(arena, (ZyAstSpec){.kind = ZY_AST_NAME, .span = zy_span(37, 38),
                                     .as.name.type_name = zy_span(40, 47)})
    };
    ZyAstSpec func = {
        .kind = ZY_AST_FUNC, .span = zy_span(17, 58),
        .as.func = {.name = zy_span(22, 23), .params = {params, 3}, .body = zy_null_block(arena, 54)}
    };
    ZyAstList saved = zy_ast_view(zy_build(arena, func))->as.func.params;
    params[0] = NULL;
    assert(saved.count == 3 && saved.items != params);
    ZySourceSpan whole = zy_ast_view(saved.items[0])->as.name.type_name;
    ZySourceSpan absent = zy_ast_view(saved.items[1])->as.name.type_name;
    ZySourceSpan unknown = zy_ast_view(saved.items[2])->as.name.type_name;
    zy_text(source, zy_ast_view(saved.items[0])->span, "a");
    zy_text(source, whole, "whole");
    assert(!absent.file_id && !absent.begin && !absent.end);
    zy_text(source, unknown, "Missing");
#ifdef ZY_AST_WITH_TYPES
    ZyType type;
    ZySourceSpan real = sealed->as.assign.type_name;
    assert(zy_type_from_name(source + real.begin, real.end - real.begin, &type));
    assert(type == ZY_TYPE_REAL && zy_type_check(type, ZY_TYPE_WHOLE) == ZY_CHECK_RUNTIME);
    assert(zy_type_from_name(source + whole.begin, whole.end - whole.begin, &type));
    assert(type == ZY_TYPE_WHOLE);
    assert(!zy_type_from_name(source + unknown.begin, unknown.end - unknown.begin, &type));
#endif

    const ZyAstNode *out = x;
    ZyAstSpec expr = {.kind = ZY_AST_EXPR_STMT, .span = zy_span(24, 32),
                      .as.single.expr = saved.items[0]};
    assert(zy_ast_make(arena, &expr, &out) == ZY_AST_BAD_INPUT && !out);
    a.as.name.element_type = zy_span(33, 36); /* crosses b */
    params[0] = zy_build(arena, a);
    assert(zy_ast_make(arena, &func, &out) == ZY_AST_BAD_INPUT && !out);
    a.as.name.element_type = zy_span(31, 33); /* overlaps the base type */
    assert(zy_ast_make(arena, &a, &out) == ZY_AST_BAD_INPUT && !out);
    a.as.name.element_type = (ZySourceSpan){8, 33, 34};
    assert(zy_ast_make(arena, &a, &out) == ZY_AST_BAD_INPUT && !out);
    a.as.name.type_name = (ZySourceSpan){0};
    a.as.name.element_type = zy_span(33, 34);
    assert(zy_ast_make(arena, &a, &out) == ZY_AST_BAD_INPUT && !out);
    a.as.name.element_type = (ZySourceSpan){0};
    ZySourceSpan bad_types[] = {{8, 27, 32}, zy_span(27, 27), zy_span(28, 27), zy_span(24, 26)};
    for (size_t i = 0; i < sizeof(bad_types) / sizeof(bad_types[0]); ++i) {
        a.as.name.type_name = bad_types[i];
        assert(zy_ast_make(arena, &a, &out) == ZY_AST_BAD_INPUT && !out);
    }
    a.as.name.type_name = zy_span(27, 36); /* crosses b */
    params[0] = zy_build(arena, a);
    assert(zy_ast_make(arena, &func, &out) == ZY_AST_BAD_INPUT && !out);
    func.as.func.params.count = 1;
    a.as.name.type_name = zy_span(27, 55); /* crosses the body */
    params[0] = zy_build(arena, a);
    assert(zy_ast_make(arena, &func, &out) == ZY_AST_BAD_INPUT && !out);

    assign.as.assign.element_type = zy_span(13, 16); /* overlaps the value */
    assert(zy_ast_make(arena, &assign, &out) == ZY_AST_BAD_INPUT && !out);
    assign.as.assign.type_name = (ZySourceSpan){0};
    assign.as.assign.element_type = zy_span(8, 12);
    assert(zy_ast_make(arena, &assign, &out) == ZY_AST_BAD_INPUT && !out);
    assign.as.assign.element_type = (ZySourceSpan){0};
    ZySourceSpan bad_assign[] = {{8, 8, 12}, zy_span(8, 8), zy_span(5, 12), zy_span(8, 16)};
    for (size_t i = 0; i < sizeof(bad_assign) / sizeof(bad_assign[0]); ++i) {
        assign.as.assign.type_name = bad_assign[i];
        assert(zy_ast_make(arena, &assign, &out) == ZY_AST_BAD_INPUT && !out);
    }
    zy_arena_destroy(arena);
    assert(!storage.live);
}

static void zy_test_postfix_and_seal(void)
{
    const char source[] = "seal result = f(x)[0].name\n";
    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    const ZyAstNode *result = zy_leaf(arena, ZY_AST_NAME, 5, 11);
    const ZyAstNode *f = zy_leaf(arena, ZY_AST_NAME, 14, 15);
    const ZyAstNode *x = zy_leaf(arena, ZY_AST_NAME, 16, 17);
    const ZyAstNode *call = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_CALL, .span = zy_span(14, 18), .as.call = {f, {&x, 1}}
    });
    const ZyAstNode *zero = zy_leaf(arena, ZY_AST_LITERAL, 19, 20);
    const ZyAstNode *index = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_INDEX, .span = zy_span(14, 21), .as.index = {call, zero}
    });
    const ZyAstNode *member = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_MEMBER, .span = zy_span(14, 26), .as.member = {index, zy_span(22, 26)}
    });
    const ZyAstNode *assign = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_ASSIGN, .span = zy_span(0, 26),
        .as.assign = {.target = result, .value = member, .is_sealed = true}
    });
    const ZyAstSpec *binding = zy_ast_view(assign);
    assert(binding->as.assign.is_sealed && binding->as.assign.target == result);
    zy_text(source, zy_ast_view(binding->as.assign.target)->span, "result");
    const ZyAstSpec *field = zy_ast_view(binding->as.assign.value);
    assert(field->kind == ZY_AST_MEMBER && field->as.member.object == index);
    zy_text(source, field->as.member.name, "name");
    const ZyAstSpec *access = zy_ast_view(field->as.member.object);
    zy_text(source, access->span, "f(x)[0]");
    assert(access->as.index.object == call && access->as.index.index == zero);
    zy_arena_destroy(arena);
    assert(!storage.live);
}

static void zy_test_assignment_targets(void)
{
    const char source[] = "items[0] = 1\nuser.name = x\n";
    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    const ZyAstNode *items = zy_leaf(arena, ZY_AST_NAME, 0, 5);
    const ZyAstNode *zero = zy_leaf(arena, ZY_AST_LITERAL, 6, 7);
    const ZyAstNode *index = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_INDEX, .span = zy_span(0, 8), .as.index = {items, zero}
    });
    const ZyAstNode *user = zy_leaf(arena, ZY_AST_NAME, 13, 17);
    const ZyAstNode *member = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_MEMBER, .span = zy_span(13, 22), .as.member = {user, zy_span(18, 22)}
    });
    ZyAstSpec writes[] = {
        {.kind = ZY_AST_ASSIGN, .span = zy_span(0, 12),
         .as.assign = {.target = index, .value = zy_leaf(arena, ZY_AST_LITERAL, 11, 12)}},
        {.kind = ZY_AST_ASSIGN, .span = zy_span(13, 26),
         .as.assign = {.target = member, .value = zy_leaf(arena, ZY_AST_NAME, 25, 26)}}
    };
    for (size_t i = 0; i < sizeof(writes) / sizeof(writes[0]); ++i) {
        const ZyAstNode *assignment = zy_build(arena, writes[i]);
        const ZyAstSpec *read = zy_ast_view(assignment);
        assert(!read->as.assign.is_sealed && read->as.assign.target == writes[i].as.assign.target);
        assert(!read->as.assign.compound_op.end);
        zy_text(source, zy_ast_view(read->as.assign.target)->span, i ? "user.name" : "items[0]");
        /* seal protects the binding, not writes through an object. */
        writes[i].as.assign.is_sealed = true;
        const ZyAstNode *out = assignment;
        assert(zy_ast_make(arena, &writes[i], &out) == ZY_AST_BAD_INPUT && !out);
        writes[i].as.assign.is_sealed = false;
        size_t end = zy_ast_view(writes[i].as.assign.target)->span.end;
        writes[i].as.assign.type_name = zy_span(end + 1, end + 2);
        assert(zy_ast_make(arena, &writes[i], &out) == ZY_AST_BAD_INPUT && !out);
    }
    zy_arena_destroy(arena);
    assert(!storage.live);
}

static void zy_test_compound_target(bool indexed)
{
    const char *const ops[] = {"+=", "-=", "*=", "/=", "//=", "%=", "**="};
    ZyTestStorage storage = {0};
    ZyAstArena *arena = zy_test_arena(&storage);
    /* The call occurs in the subscript of a[f()] or the receiver of g().id. */
    size_t start = indexed ? 2 : 0;
    const ZyAstNode *callee = zy_leaf(arena, ZY_AST_NAME, start, start + 1);
    const ZyAstNode *call = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_CALL, .span = zy_span(start, start + 3), .as.call.callee = callee
    });
    const ZyAstNode *target;
    if (indexed) {
        target = zy_build(arena, (ZyAstSpec){
            .kind = ZY_AST_INDEX, .span = zy_span(0, 6),
            .as.index = {zy_leaf(arena, ZY_AST_NAME, 0, 1), call}
        });
    } else {
        target = zy_build(arena, (ZyAstSpec){
            .kind = ZY_AST_MEMBER, .span = zy_span(0, 6), .as.member = {call, zy_span(4, 6)}
        });
    }

    for (size_t i = 0; i < sizeof(ops) / sizeof(ops[0]); ++i) {
        char source[32];
        int n = snprintf(source, sizeof(source), indexed ? "a[f()] %s 1" : "g().id%s1", ops[i]);
        assert(n > 0 && (size_t)n < sizeof(source));
        size_t begin = indexed ? 7 : 6;
        ZySourceSpan op = zy_span(begin, begin + strlen(ops[i]));
#ifdef ZY_AST_WITH_LEXER
        ZyTokenStream *tokens = NULL;
        assert(zy_tokens_open((ZySource){source, (size_t)n, 7}, &tokens) == ZY_LEX_READY);
        ZyToken token;
        do {
            token = zy_tokens_advance(tokens);
            assert(token.kind != ZY_T_EOF && token.kind != ZY_T_INVALID);
        } while (token.span.begin < begin);
        assert(token.kind == ZY_T_OPERATOR && token.span.begin == begin);
        op = token.span;
        zy_tokens_close(tokens);
#endif
        const ZyAstNode *one = zy_leaf(arena, ZY_AST_LITERAL, (size_t)n - 1, (size_t)n);
        ZyAstSpec spec = {.kind = ZY_AST_ASSIGN, .span = zy_span(0, (size_t)n),
                          .as.assign = {.target = target, .value = one, .compound_op = op}};
        const ZyAstSpec *update = zy_ast_view(zy_build(arena, spec));
        const ZyAstSpec *lhs = zy_ast_view(update->as.assign.target);
        assert((indexed ? lhs->as.index.index : lhs->as.member.object) == call);
        assert(update->as.assign.value == one);
        zy_text(source, lhs->span, indexed ? "a[f()]" : "g().id");
        zy_text(source, update->as.assign.compound_op, ops[i]);
        zy_text(source, zy_ast_view(update->as.assign.value)->span, "1");
    }

    const ZyAstNode *one = zy_leaf(arena, ZY_AST_LITERAL, 10, 11);
    ZyAstSpec update = {.kind = ZY_AST_ASSIGN, .span = zy_span(0, 11),
                        .as.assign = {.target = target, .value = one, .compound_op = zy_span(7, 9)}};
    const ZyAstNode *out = target;
    update.as.assign.is_sealed = true;
    assert(zy_ast_make(arena, &update, &out) == ZY_AST_BAD_INPUT && !out);
    update.as.assign.is_sealed = false;
    update.as.assign.type_name = zy_span(7, 8);
    assert(zy_ast_make(arena, &update, &out) == ZY_AST_BAD_INPUT && !out);
    update.as.assign.type_name = (ZySourceSpan){0};
    update.as.assign.target = callee;
    assert(zy_ast_make(arena, &update, &out) == ZY_AST_BAD_INPUT && !out);
    update.as.assign.target = target;
    ZySourceSpan invalid[] = {
        {8, 7, 9}, zy_span(7, 7), zy_span(9, 7), zy_span(7, 8),
        zy_span(6, 10), zy_span(5, 7), zy_span(9, 11)
    };
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        update.as.assign.compound_op = invalid[i];
        assert(zy_ast_make(arena, &update, &out) == ZY_AST_BAD_INPUT && !out);
    }
    /* Expanding to target = target + 1 would run f() or g() twice. */
    update.as.assign.compound_op = zy_span(7, 9);
    update.as.assign.value = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_BINARY, .span = zy_span(0, 11),
        .as.binary = {.op = zy_span(7, 8), .left = target, .right = one}
    });
    assert(zy_ast_make(arena, &update, &out) == ZY_AST_BAD_INPUT && !out);
    update.as.assign.value = one;
    storage.fail = true;
    assert(zy_ast_make(arena, &update, &out) == ZY_AST_OOM && !out);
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
    const ZyAstNode *foreign_item = zy_leaf(other, ZY_AST_LITERAL, 4, 5);
    const ZyAstNode *name = zy_leaf(arena, ZY_AST_NAME, 0, 1);
    const ZyAstNode *literal = zy_leaf(arena, ZY_AST_LITERAL, 4, 5);
    const ZyAstNode *block = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_BLOCK, .span = zy_span(10, 10), .as.children = {NULL, 0}
    });
    const ZyAstNode *stop = zy_leaf(arena, ZY_AST_STOP, 8, 11);
    const ZyAstNode *args[] = {name, NULL};
    ZySourceSpan all = zy_span(0, 10), op = zy_span(2, 3);
    const ZyAstNode *give = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_GIVE, .span = all, .as.single.expr = literal
    });
    const ZyAstNode *noop = zy_leaf(arena, ZY_AST_NULL, 6, 10);
    const ZyAstNode *body = zy_null_block(arena, 1);
    const ZyAstNode *rescue = zy_null_block(arena, 10);
    const ZyAstNode *ensure = zy_null_block(arena, 20);
    const ZyAstNode *overlap = zy_null_block(arena, 4);
    const ZyAstNode *foreign_block = zy_null_block(other, 10);
    ZySourceSpan whole = zy_span(0, 24);
    const ZyAstNode *simple = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_WHEN, .span = all, .as.when = {.condition = name, .body = block}
    });
    const ZyAstNode *with_else = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_WHEN, .span = all, .as.when = {name, block, {NULL, 0}, block}
    });
    const ZyAstNode *with_maybe = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_WHEN, .span = all, .as.when = {name, block, {&simple, 1}, NULL}
    });
    /* A top-level give is a context error for the semantic analyzer. */
    const ZyAstNode *module = zy_build(arena, (ZyAstSpec){
        .kind = ZY_AST_MODULE, .span = all, .as.children = {&give, 1}
    });
    assert(zy_ast_view(module)->as.children.items[0] == give);
    ZyAstSpec invalid[] = {
        {.kind = (ZyAstKind)99, .span = all},
        {.kind = ZY_AST_MAP, .span = all, .as.children = {&literal, 1}},
        {.kind = ZY_AST_SET, .span = all, .as.children = {&foreign_item, 1}},
        {.kind = ZY_AST_TUPLE, .span = all, .as.children = {&noop, 1}},
        {.kind = ZY_AST_SLICE, .span = all, .as.slice = {.start = literal}},
        {.kind = ZY_AST_SLICE, .span = all, .as.slice = {.object = name, .stop = foreign_item}},
        {.kind = ZY_AST_SLICE, .span = all, .as.slice = {.object = name, .step = noop}},
        {.kind = ZY_AST_SLICE, .span = all, .as.slice = {name, literal, name, NULL}},
        {.kind = ZY_AST_TRIGGER, .span = all, .as.single.expr = NULL},
        {.kind = ZY_AST_TRIGGER, .span = all, .as.single.expr = block},
        {.kind = ZY_AST_TRIGGER, .span = all, .as.single.expr = foreign_item},
        {.kind = ZY_AST_TRIGGER, .span = zy_span(5, 10), .as.single.expr = literal},
        {.kind = ZY_AST_ATTEMPT, .span = whole, .as.attempt = {NULL, rescue, ensure}},
        {.kind = ZY_AST_ATTEMPT, .span = whole, .as.attempt = {body, NULL, NULL}},
        {.kind = ZY_AST_ATTEMPT, .span = whole, .as.attempt = {literal, rescue, ensure}},
        {.kind = ZY_AST_ATTEMPT, .span = whole, .as.attempt = {body, noop, ensure}},
        {.kind = ZY_AST_ATTEMPT, .span = whole, .as.attempt = {body, NULL, noop}},
        {.kind = ZY_AST_ATTEMPT, .span = whole, .as.attempt = {body, foreign_block, NULL}},
        {.kind = ZY_AST_ATTEMPT, .span = whole, .as.attempt = {body, ensure, rescue}},
        {.kind = ZY_AST_ATTEMPT, .span = whole, .as.attempt = {rescue, body, NULL}},
        {.kind = ZY_AST_ATTEMPT, .span = whole, .as.attempt = {body, overlap, NULL}},
        {.kind = ZY_AST_ATTEMPT, .span = whole, .as.attempt = {body, NULL, overlap}},
        {.kind = ZY_AST_ATTEMPT, .span = whole, .as.attempt = {body, rescue, rescue}},
        {.kind = ZY_AST_ATTEMPT, .span = zy_span(2, 24), .as.attempt = {body, rescue, NULL}},
        {.kind = ZY_AST_ATTEMPT, .span = all, .as.attempt = {body, rescue, NULL}},
        {.kind = ZY_AST_ATTEMPT, .span = zy_span(0, 23), .as.attempt = {body, rescue, ensure}},
        {.kind = ZY_AST_NAME, .span = zy_span(1, 1)},
        {.kind = ZY_AST_EXPR_STMT, .span = {8, 0, 1}, .as.single.expr = name},
        {.kind = ZY_AST_LITERAL, .span = zy_span(6, 2)},
        {.kind = ZY_AST_STOP, .span = zy_span(8, 7)},
        {.kind = ZY_AST_SKIP, .span = zy_span(2, 2)},
        {.kind = ZY_AST_NULL, .span = zy_span(0, 0)},
        {.kind = ZY_AST_EXPR_STMT, .span = all, .as.single.expr = noop},
        {.kind = ZY_AST_WHEN, .span = all, .as.when = {.body = block}},
        {.kind = ZY_AST_WHEN, .span = all, .as.when = {.condition = noop, .body = block}},
        {.kind = ZY_AST_WHEN, .span = all, .as.when = {.condition = name, .body = noop}},
        {.kind = ZY_AST_WHEN, .span = all, .as.when = {name, block, {NULL, 0}, literal}},
        {.kind = ZY_AST_WHEN, .span = all, .as.when = {name, block, {NULL, 1}, NULL}},
        {.kind = ZY_AST_WHEN, .span = all, .as.when = {name, block, {&simple, SIZE_MAX}, NULL}},
        {.kind = ZY_AST_WHEN, .span = all, .as.when = {name, block, {&block, 1}, NULL}},
        {.kind = ZY_AST_WHEN, .span = all, .as.when = {name, block, {&with_else, 1}, NULL}},
        {.kind = ZY_AST_WHEN, .span = all, .as.when = {name, block, {&with_maybe, 1}, NULL}},
        {.kind = ZY_AST_UNTIL, .span = all, .as.until = {NULL, block}},
        {.kind = ZY_AST_UNTIL, .span = all, .as.until = {noop, block}},
        {.kind = ZY_AST_UNTIL, .span = all, .as.until = {name, give}},
        {.kind = ZY_AST_INDEX, .span = all, .as.index = {NULL, literal}},
        {.kind = ZY_AST_INDEX, .span = all, .as.index = {name, NULL}},
        {.kind = ZY_AST_INDEX, .span = all, .as.index = {name, noop}},
        {.kind = ZY_AST_INDEX, .span = all, .as.index = {foreign, literal}},
        {.kind = ZY_AST_INDEX, .span = zy_span(0, 3), .as.index = {name, literal}},
        {.kind = ZY_AST_MEMBER, .span = all, .as.member = {block, op}},
        {.kind = ZY_AST_MEMBER, .span = all, .as.member = {name, zy_span(4, 4)}},
        {.kind = ZY_AST_MEMBER, .span = all, .as.member = {name, zy_span(8, 11)}},
        {.kind = ZY_AST_MEMBER, .span = all, .as.member = {name, {8, 2, 3}}},
        {.kind = ZY_AST_UNARY, .span = all, .as.unary = {op, NULL}},
        {.kind = ZY_AST_UNARY, .span = all, .as.unary = {zy_span(3, 3), name}},
        {.kind = ZY_AST_BINARY, .span = all, .as.binary = {op, name, NULL, 0}},
        {.kind = ZY_AST_BINARY, .span = all, .as.binary = {op, foreign, literal, 0}},
        {.kind = ZY_AST_BINARY, .span = all, .as.binary = {op, name, literal, (ZyAstBinaryOp)99}},
        {.kind = ZY_AST_BINARY, .span = all, .as.binary = {{8, 2, 3}, name, literal, 0}},
        {.kind = ZY_AST_ASSIGN, .span = all, .as.assign = {.target = literal, .value = name}},
        {.kind = ZY_AST_ASSIGN, .span = all, .as.assign = {.target = name, .value = block}},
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
        {.kind = ZY_AST_LIST, .span = zy_span(0, 1)},
        {.kind = ZY_AST_LIST, .span = all, .as.children = {NULL, 1}},
        {.kind = ZY_AST_LIST, .span = all, .as.children = {&literal, SIZE_MAX}},
        {.kind = ZY_AST_LIST, .span = all, .as.children = {&name, 1}},
        {.kind = ZY_AST_LIST, .span = zy_span(0, 5), .as.children = {&literal, 1}},
        {.kind = ZY_AST_LIST, .span = zy_span(0, 12), .as.children = {&stop, 1}},
        {.kind = ZY_AST_LIST, .span = all, .as.children = {&foreign_item, 1}},
        {.kind = ZY_AST_BLOCK, .span = all, .as.children = {&name, 1}},
        {.kind = ZY_AST_MODULE, .span = all, .as.children = {&block, 1}},
        {.kind = ZY_AST_MODULE, .span = all, .as.children = {&stop, 1}},
        {.kind = ZY_AST_MODULE, .span = {8, 0, 11}, .as.children = {&stop, 1}},
        {.kind = ZY_AST_MODULE, .span = zy_span(1, 5), .as.children = {NULL, 0}},
        {.kind = ZY_AST_USE, .span = zy_span(0, 2), .as.module_name = op},
        {.kind = ZY_AST_CYCLE, .span = all, .as.cycle = {zy_span(4, 3), name, block}},
        {.kind = ZY_AST_CYCLE, .span = all, .as.cycle = {op, NULL, block}},
        {.kind = ZY_AST_CYCLE, .span = all, .as.cycle = {op, name, literal}},
        {.kind = ZY_AST_FUNC, .span = all, .as.func = {.name = zy_span(9, 11), .body = block}},
        {.kind = ZY_AST_FUNC, .span = all,
         .as.func = {.name = op, .params = {&literal, 1}, .body = block}},
        {.kind = ZY_AST_FUNC, .span = all, .as.func = {.name = op, .body = NULL}},
        {.kind = ZY_AST_BLUEPRINT, .span = all,
         .as.blueprint = {.name = op, .bases = {&literal, 1}, .body = block}},
        {.kind = ZY_AST_BLUEPRINT, .span = all,
         .as.blueprint = {.name = op, .bases = {&foreign, 1}, .body = block}},
        {.kind = ZY_AST_BLUEPRINT, .span = all, .as.blueprint = {.name = op, .body = give}},
        {.kind = ZY_AST_BLUEPRINT, .span = all, .as.blueprint = {.name = {7, 2, 2}, .body = block}}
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
    zy_test_source_span();
#ifdef ZY_AST_WITH_LEXER
    zy_test_lexer_spans();
    zy_test_lexer_annotations();
#endif
    zy_test_module();
    zy_test_lists();
    zy_test_list_literals();
    zy_test_nested_blocks();
    zy_test_give();
    zy_test_async_func();
    zy_test_blueprint();
    zy_test_blueprint_meta();
    zy_test_branches();
    zy_test_nested_when();
    zy_test_attempt();
    zy_test_nested_attempt();
    zy_test_ensure_context();
    zy_test_annotations();
    zy_test_postfix_and_seal();
    zy_test_assignment_targets();
    zy_test_compound_target(true);
    zy_test_compound_target(false);
    zy_test_membership();
    zy_test_bad_input();
    zy_test_oom();
    puts("OK: AST structure, spans, copied lists, nested blocks, give, async/await, blueprint, meta, "
         "when, until, null, index, member, seal, type annotations, list literals, compound assignments, "
         "attempt, rescue, ensure, trigger, not within, bad input, OOM");
    return 0;
}
