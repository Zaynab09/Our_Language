#include "descent.h"
#include "lexer/lexer.h"
#include "support/check.h"
#include "zyron/semantic.h"
#include "zyron/source_span.h"

#include <stdbool.h>
#include <string.h>

/* Test-only bridge for the current prototype interfaces. Each text has a
 * distinct address so repeated names retain their own diagnostic spans. */
typedef struct {
    ZyExprToken tokens[32];
    ZySourceSpan spans[32];
    size_t count;
} ZyInput;

static ZyExprTokenKind zy_kind(ZyToken token) {
    switch (token.kind) {
        case ZY_T_NAME: return ZY_NAME;
        case ZY_T_WHOLE: return ZY_ATOM;
        case ZY_T_KEYWORD:
            ZY_CHECK(token.code == ZY_KW_FUNC || token.code == ZY_KW_GIVE ||
                     token.code == ZY_KW_EMIT || token.code == ZY_KW_SEAL);
            return ZY_KEYWORD;
        case ZY_T_INDENT: return ZY_INDENT;
        case ZY_T_DEDENT: return ZY_DEDENT;
        case ZY_T_NEWLINE: return ZY_NEWLINE;
        case ZY_T_EOF: return ZY_EOF;
        default: break;
    }
    switch (token.code) {
        case ZY_D_LPAREN: return ZY_OPEN;
        case ZY_D_RPAREN: return ZY_CLOSE;
        case ZY_D_COMMA: return ZY_COMMA;
        case ZY_D_COLON: return ZY_COLON;
        case ZY_OP_ASSIGN: return ZY_ASSIGN;
        default: ZY_CHECK(false);
    }
}

static bool zy_read_tokens(ZyAstArena *arena, ZySource source, ZyInput *input) {
    ZyTokenStream *stream = NULL;
    ZyLexStatus status = zy_tokens_open(source, &stream);
    if (status == ZY_LEX_OOM) {
        ZY_CHECK(!stream);
        return false;
    }
    ZY_CHECK(status == ZY_LEX_READY);
    for (;;) {
        ZyToken token = zy_tokens_advance(stream);
        ZySourceSpan span = token.span;
        ZY_CHECK(span.file_id == source.file_id);
        ZY_CHECK(span.begin <= span.end && span.end <= source.length);
        size_t len = span.end - span.begin;
        char *text = zy_arena_alloc(arena, len + 1);
        if (!text) {
            zy_tokens_close(stream);
            return false;
        }
        memcpy(text, source.bytes + span.begin, len);
        text[len] = '\0';
        size_t i = input->count++;
        ZY_CHECK(i < sizeof(input->tokens) / sizeof(input->tokens[0]));
        input->tokens[i] = (ZyExprToken){zy_kind(token), text};
        input->spans[i] = span;
        if (token.kind == ZY_T_EOF) break;
    }
    zy_tokens_close(stream);
    return true;
}

static size_t zy_index(const ZyInput *input, const char *text) {
    size_t i = 0;
    while (i < input->count && input->tokens[i].text != text) ++i;
    ZY_CHECK(i < input->count);
    return i;
}

static const ZyAstNode *zy_make(ZyAstArena *arena, ZyAstSpec spec) {
    const ZyAstNode *node = NULL;
    ZyAstStatus status = zy_ast_make(arena, &spec, &node);
    ZY_CHECK((status == ZY_AST_OK && node) || (status == ZY_AST_OOM && !node));
    return node;
}

/* Only the shapes used below: one function with up to two parameters
 * and one or two statements returning or emitting a name or integer. */
static const ZyAstNode *zy_build_module(ZyAstArena *arena, const ZyInput *input,
                                        ZySourceSpan module) {
    ZyProgramStorage *storage = zy_arena_alloc(arena, sizeof(*storage));
    if (!storage) return NULL;
    ZyProgramResult result = zy_parse_program(input->tokens, input->count, storage);
    ZY_CHECK(result.root && !result.error && result.root->kind == ZY_PROGRAM);
    const ZyStmt *fn = result.root->first;
    ZY_CHECK(fn && fn->kind == ZY_FUNC && !fn->next && fn->body);
    const ZyAstNode *params[2], *statements[2];
    ZY_CHECK(fn->parameter_count <= 2);
    for (size_t p = 0; p < fn->parameter_count; ++p) {
        size_t i = zy_index(input, fn->parameters[2 * p].text);
        params[p] = zy_make(arena, (ZyAstSpec){.kind = ZY_AST_NAME, .span = input->spans[i]});
        if (!params[p]) return NULL;
    }
    size_t count = 0;
    for (const ZyStmt *s = fn->body->first; s; s = s->next) {
        ZY_CHECK(count < 2 && (s->kind == ZY_GIVE || s->kind == ZY_EMIT));
        ZY_CHECK(s->expr && !s->expr->left && !s->expr->right);
        size_t i = zy_index(input, s->expr->text);
        ZY_CHECK(i > 0 && input->tokens[i - 1].kind == ZY_KEYWORD);
        ZyAstKind kind = input->tokens[i].kind == ZY_NAME ? ZY_AST_NAME : ZY_AST_LITERAL;
        const ZyAstNode *expr = zy_make(arena, (ZyAstSpec){.kind = kind, .span = input->spans[i]});
        if (!expr) return NULL;
        ZySourceSpan span = input->spans[i - 1];
        span.end = input->spans[i].end;
        statements[count] = zy_make(arena, (ZyAstSpec){
            .kind = s->kind == ZY_GIVE ? ZY_AST_GIVE : ZY_AST_EMIT,
            .span = span, .as.single.expr = expr});
        if (!statements[count]) return NULL;
        ++count;
    }
    ZY_CHECK(count);
    ZySourceSpan body = zy_ast_view(statements[0])->span;
    body.end = module.end;
    const ZyAstNode *block = zy_make(arena, (ZyAstSpec){
        .kind = ZY_AST_BLOCK, .span = body, .as.children = {statements, count}});
    if (!block) return NULL;
    const ZyAstNode *func = zy_make(arena, (ZyAstSpec){
        .kind = ZY_AST_FUNC, .span = module,
        .as.func = {input->spans[zy_index(input, fn->name)], {params, fn->parameter_count}, block}});
    if (!func) return NULL;
    return zy_make(arena, (ZyAstSpec){
        .kind = ZY_AST_MODULE, .span = module, .as.children = {&func, 1}});
}

typedef struct {
    const char *source;
    ZySemanticStatus expected;
    const char *location;
    bool stream;
} ZyExample;

static bool zy_analyze_example(ZyAstArena *arena, const ZyExample *example) {
    ZySource source = {example->source, strlen(example->source), 17};
    ZyInput input = {0};
    if (!zy_read_tokens(arena, source, &input)) return false;
    ZySourceSpan full = {source.file_id, 0, source.length};
    const ZyAstNode *module = zy_build_module(arena, &input, full);
    if (!module) return false;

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
            if (status == ZY_SEMANTIC_DUPLICATE_PARAM) {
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

/* The pinned parser does not handle seal yet. Build both assignments from
 * the lexer's spans, then run the real analyzer after closing the stream. */
static void zy_test_seal(ZyAstArena *arena) {
    const char text[] = "x = 1\nseal x = 2\n";
    ZyInput input = {0};
    ZY_CHECK(zy_read_tokens(arena, (ZySource){text, sizeof(text) - 1, 17}, &input));
    ZY_CHECK(input.count == 10 && input.tokens[0].kind == ZY_NAME);
    ZY_CHECK(!strcmp(input.tokens[0].text, "x") && input.tokens[1].kind == ZY_ASSIGN);
    ZY_CHECK(input.tokens[4].kind == ZY_KEYWORD && !strcmp(input.tokens[4].text, "seal"));
    ZY_CHECK(input.tokens[5].kind == ZY_NAME && !strcmp(input.tokens[5].text, "x"));
    const ZyAstNode *assignments[2];
    for (size_t i = 0; i < 2; ++i) {
        size_t start = i ? 4 : 0;
        bool sealed = input.tokens[start].kind == ZY_KEYWORD;
        size_t name = start + (sealed ? 1 : 0);
        const ZyAstNode *target = zy_make(arena, (ZyAstSpec){
            .kind = ZY_AST_NAME, .span = input.spans[name]});
        const ZyAstNode *value = zy_make(arena, (ZyAstSpec){
            .kind = ZY_AST_LITERAL, .span = input.spans[name + 2]});
        ZySourceSpan assignment = input.spans[start];
        assignment.end = input.spans[name + 2].end;
        assignments[i] = zy_make(arena, (ZyAstSpec){
            .kind = ZY_AST_ASSIGN, .span = assignment,
            .as.assign = {.target = target, .value = value, .is_sealed = sealed}});
        ZY_CHECK(assignments[i] && zy_ast_view(assignments[i])->as.assign.is_sealed == sealed);
    }
    ZySourceSpan span = zy_ast_view(assignments[1])->span;
    ZY_CHECK(span.file_id == 17 && span.begin == 6 && span.end == sizeof(text) - 2);
    ZY_CHECK(!memcmp(text + span.begin, "seal x = 2", span.end - span.begin));
    const ZyAstNode *module = zy_make(arena, (ZyAstSpec){
        .kind = ZY_AST_MODULE, .span = {17, 0, sizeof(text) - 1},
        .as.children = {assignments, 2}});
    ZY_CHECK(module);
    size_t live = zy_test_live_blocks();
    ZySemantic semantic;
    ZY_CHECK(zy_semantic_analyze(&semantic, module, text, sizeof(text) - 1)
             == ZY_SEMANTIC_SEAL_DECLARED);
    ZY_CHECK(semantic.error.file_id == 17 && semantic.error.begin == 11 && semantic.error.end == 12);
    zy_semantic_free(&semantic);
    ZY_CHECK(zy_test_live_blocks() == live);

    ZyScope *outer = zy_scope_new(NULL);
    ZY_CHECK(outer && zy_scope_declare(outer, input.tokens[0].text) == 0);
    size_t before = zy_test_live_blocks();
    ZY_CHECK(zy_scope_declare_sealed(outer, input.tokens[5].text) == ZY_SCOPE_SEALED);
    ZY_CHECK(zy_test_live_blocks() == before && outer->count == 1 && !outer->symbols[0].sealed);
    ZyScope *inner = zy_scope_new(outer);
    ZY_CHECK(inner && zy_scope_declare_sealed(inner, input.tokens[5].text) == 0);
    zy_arena_reset(arena);
    ZY_CHECK(zy_scope_declare(outer, "x") == 0);
    ZY_CHECK(zy_scope_declare(inner, "x") == ZY_SCOPE_SEALED);
    zy_scope_free(inner);
    zy_scope_free(outer);
}

int main(void) {
    zy_test_start();
    const ZyExample examples[] = {
        {"func f(x):\n    emit x\n    give 2\n", ZY_SEMANTIC_GIVE_IN_STREAM, "give 2", false},
        {"func f(x):\n    give x\n    emit 1\n", ZY_SEMANTIC_GIVE_IN_STREAM, "give x", false},
        {"func f(x):\n    emit missing\n", ZY_SEMANTIC_UNKNOWN_NAME, "missing", false},
        {"func f(x, x):\n    give x\n", ZY_SEMANTIC_DUPLICATE_PARAM, "x", false},
        {"func f(x, y):\n    emit x\n    emit y\n", ZY_SEMANTIC_OK, NULL, true},
        {"func f(x):\n    give x\n", ZY_SEMANTIC_OK, NULL, false},
    };
    /* Small blocks exercise partial construction and reuse after each failure. */
    ZyAstArena *arena = zy_arena_create(zy_default_allocator(), 128);
    ZY_CHECK(arena);
    size_t baseline = zy_test_live_blocks();
    ZY_CHECK(baseline > 0); /* Detect a build without working allocation wrappers. */
    zy_test_seal(arena);
    ZY_CHECK(zy_test_live_blocks() == baseline);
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
    printf("semantic memory: 6 programs, seal scope, %zu allocation failures, zero live blocks\n",
           failures);
    return 0;
}
