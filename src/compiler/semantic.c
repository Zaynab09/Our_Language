#include "zyron/semantic.h"

#include <stdlib.h>
#include <string.h>

/* LANGUAGE_SPEC.md, section 14 */
static const char *const builtins[] = {"show", "iter",  "next", "span", "input",
                                       "len",  "type", "whole", "real", "text"};

static const char *name_text(ZySemantic *semantic, ZySpan span)
{
    size_t size = span.end - span.begin;
    memcpy(semantic->name, semantic->source + span.begin, size);
    semantic->name[size] = '\0';
    return semantic->name;
}

ZyNameRef zy_semantic_resolve(ZySemantic *semantic, ZyScope *scope, ZySpan name)
{
    const char *text = name_text(semantic, name);
    ZyScope *globals = semantic->functions[0].scope;

    int index = zy_scope_find(scope, text);
    if (index != -1) {
        return (ZyNameRef){scope == globals ? ZY_NAME_GLOBAL : ZY_NAME_LOCAL,
                           index};
    }
    index = zy_scope_capture(scope, text);
    if (index == ZY_SCOPE_NO_MEMORY) {
        return (ZyNameRef){ZY_NAME_NO_MEMORY, -1};
    }
    if (index >= 0) {
        return (ZyNameRef){ZY_NAME_CAPTURE, index};
    }
    index = zy_scope_find(globals, text);
    if (index != -1) {
        return (ZyNameRef){ZY_NAME_GLOBAL, index};
    }
    for (size_t i = 0; i < sizeof(builtins) / sizeof(builtins[0]); i++) {
        if (strcmp(builtins[i], text) == 0) {
            return (ZyNameRef){ZY_NAME_BUILTIN, -1};
        }
    }
    return (ZyNameRef){ZY_NAME_UNKNOWN, -1};
}

static ZySemanticStatus fail(ZySemantic *semantic, ZySemanticStatus status,
                             ZySpan span)
{
    semantic->error = span;
    return status;
}

static ZySemanticStatus declare(ZySemantic *semantic, ZyScope *scope, ZySpan name)
{
    /* The AST has no seal yet, so running out of memory is the only failure. */
    return zy_scope_declare(scope, name_text(semantic, name)) < 0
               ? fail(semantic, ZY_SEMANTIC_NO_MEMORY, name)
               : ZY_SEMANTIC_OK;
}

/* Declares everything a function binds, without entering nested functions. */
static ZySemanticStatus declare_all(ZySemantic *semantic, ZyScope *scope,
                                    ZyAstList statements, int depth)
{
    for (size_t i = 0; i < statements.count; i++) {
        const ZyAstSpec *spec = zy_ast_view(statements.items[i]);
        if (depth >= ZY_SEMANTIC_MAX_DEPTH) {
            return fail(semantic, ZY_SEMANTIC_TOO_DEEP, spec->span);
        }
        ZySemanticStatus status = ZY_SEMANTIC_OK;
        if (spec->kind == ZY_AST_ASSIGN) {
            status = declare(semantic, scope,
                             zy_ast_view(spec->as.assign.target)->span);
        } else if (spec->kind == ZY_AST_FUNC) {
            status = declare(semantic, scope, spec->as.func.name);
        } else if (spec->kind == ZY_AST_USE) {
            status = declare(semantic, scope, spec->as.module_name);
        } else if (spec->kind == ZY_AST_CYCLE) {
            status = declare(semantic, scope, spec->as.cycle.name);
            if (status == ZY_SEMANTIC_OK) {
                status = declare_all(semantic, scope,
                                     zy_ast_view(spec->as.cycle.body)->as.children,
                                     depth + 1);
            }
        }
        if (status != ZY_SEMANTIC_OK) {
            return status;
        }
    }
    return ZY_SEMANTIC_OK;
}

static ZySemanticStatus visit(ZySemantic *semantic, size_t function,
                              const ZyAstNode *node, bool in_cycle, int depth);

static ZySemanticStatus visit_all(ZySemantic *semantic, size_t function,
                                  ZyAstList list, bool in_cycle, int depth)
{
    ZySemanticStatus status = ZY_SEMANTIC_OK;
    for (size_t i = 0; i < list.count && status == ZY_SEMANTIC_OK; i++) {
        status = visit(semantic, function, list.items[i], in_cycle, depth);
    }
    return status;
}

/* node is a FUNC, or the MODULE when parent is NULL. */
static ZySemanticStatus analyze_function(ZySemantic *semantic, ZyScope *parent,
                                         const ZyAstNode *node, int depth)
{
    const ZyAstSpec *spec = zy_ast_view(node);
    if (semantic->count == semantic->capacity) {
        size_t capacity = semantic->capacity == 0 ? 8 : semantic->capacity * 2;
        ZySemanticFunction *functions =
            realloc(semantic->functions, capacity * sizeof(*functions));
        if (functions == NULL) {
            return fail(semantic, ZY_SEMANTIC_NO_MEMORY, spec->span);
        }
        semantic->functions = functions;
        semantic->capacity = capacity;
    }
    ZyScope *scope = zy_scope_new(parent);
    if (scope == NULL) {
        return fail(semantic, ZY_SEMANTIC_NO_MEMORY, spec->span);
    }
    size_t index = semantic->count++;
    semantic->functions[index] = (ZySemanticFunction){.node = node, .scope = scope};

    ZyAstList statements = spec->as.children;
    if (spec->kind == ZY_AST_FUNC) {
        ZyAstList params = spec->as.func.params;
        for (size_t i = 0; i < params.count; i++) {
            ZySpan name = zy_ast_view(params.items[i])->span;
            if (zy_scope_find(scope, name_text(semantic, name)) != -1) {
                return fail(semantic, ZY_SEMANTIC_DUPLICATE_PARAM, name);
            }
            ZySemanticStatus status = declare(semantic, scope, name);
            if (status != ZY_SEMANTIC_OK) {
                return status;
            }
        }
        semantic->functions[index].arity = params.count;
        statements = zy_ast_view(spec->as.func.body)->as.children;
    }

    ZySemanticStatus status = declare_all(semantic, scope, statements, depth);
    return status == ZY_SEMANTIC_OK
               ? visit_all(semantic, index, statements, false, depth + 1)
               : status;
}

static ZySemanticStatus visit(ZySemantic *semantic, size_t function,
                              const ZyAstNode *node, bool in_cycle, int depth)
{
    const ZyAstSpec *spec = zy_ast_view(node);
    if (depth >= ZY_SEMANTIC_MAX_DEPTH) {
        return fail(semantic, ZY_SEMANTIC_TOO_DEEP, spec->span);
    }
    ZyScope *scope = semantic->functions[function].scope;
    ZySemanticStatus status;

    switch (spec->kind) {
    case ZY_AST_NAME:
        switch (zy_semantic_resolve(semantic, scope, spec->span).kind) {
        case ZY_NAME_UNKNOWN:
            return fail(semantic, ZY_SEMANTIC_UNKNOWN_NAME, spec->span);
        case ZY_NAME_NO_MEMORY:
            return fail(semantic, ZY_SEMANTIC_NO_MEMORY, spec->span);
        default:
            return ZY_SEMANTIC_OK;
        }
    case ZY_AST_LITERAL:
    case ZY_AST_USE:
        return ZY_SEMANTIC_OK;
    case ZY_AST_UNARY:
        return visit(semantic, function, spec->as.unary.operand, in_cycle, depth + 1);
    case ZY_AST_BINARY:
        status = visit(semantic, function, spec->as.binary.left, in_cycle, depth + 1);
        return status == ZY_SEMANTIC_OK
                   ? visit(semantic, function, spec->as.binary.right, in_cycle, depth + 1)
                   : status;
    case ZY_AST_CALL:
        status = visit(semantic, function, spec->as.call.callee, in_cycle, depth + 1);
        return status == ZY_SEMANTIC_OK
                   ? visit_all(semantic, function, spec->as.call.args, in_cycle, depth + 1)
                   : status;
    case ZY_AST_ASSIGN:
        return visit(semantic, function, spec->as.assign.value, in_cycle, depth + 1);
    case ZY_AST_BLOCK:
    case ZY_AST_MODULE:
        return visit_all(semantic, function, spec->as.children, in_cycle, depth + 1);
    case ZY_AST_CYCLE:
        status = visit(semantic, function, spec->as.cycle.source, in_cycle, depth + 1);
        return status == ZY_SEMANTIC_OK
                   ? visit(semantic, function, spec->as.cycle.body, true, depth + 1)
                   : status;
    case ZY_AST_FUNC:
        return analyze_function(semantic, scope, node, depth + 1);
    case ZY_AST_GIVE:
    case ZY_AST_EMIT:
        if (function == 0) {
            return fail(semantic,
                        spec->kind == ZY_AST_GIVE ? ZY_SEMANTIC_GIVE_OUTSIDE_FUNC
                                                  : ZY_SEMANTIC_EMIT_OUTSIDE_FUNC,
                        spec->span);
        }
        /* A stream only emits, whichever of the two comes first. */
        ZySemanticFunction *current = &semantic->functions[function];
        if (spec->kind == ZY_AST_EMIT) {
            current->is_stream = true;
        } else if (current->give.end == 0) {
            current->give = spec->span;
        }
        if (current->is_stream && current->give.end != 0) {
            return fail(semantic, ZY_SEMANTIC_GIVE_IN_STREAM, current->give);
        }
        return visit(semantic, function, spec->as.single.expr, in_cycle, depth + 1);
    case ZY_AST_EXPR_STMT:
        return visit(semantic, function, spec->as.single.expr, in_cycle, depth + 1);
    case ZY_AST_STOP:
        return in_cycle ? ZY_SEMANTIC_OK
                        : fail(semantic, ZY_SEMANTIC_STOP_OUTSIDE_CYCLE, spec->span);
    case ZY_AST_SKIP:
        return in_cycle ? ZY_SEMANTIC_OK
                        : fail(semantic, ZY_SEMANTIC_SKIP_OUTSIDE_CYCLE, spec->span);
    }
    return fail(semantic, ZY_SEMANTIC_BAD_INPUT, spec->span);
}

ZySemanticStatus zy_semantic_analyze(ZySemantic *result,
                                     const ZyAstNode *module,
                                     const char *source, size_t length)
{
    *result = (ZySemantic){.source = source};
    const ZyAstSpec *spec = zy_ast_view(module);
    /* The factory keeps every span inside the module, so this covers them all. */
    if (spec == NULL || spec->kind != ZY_AST_MODULE || spec->span.end != length ||
        source == NULL) {
        return ZY_SEMANTIC_BAD_INPUT;
    }
    result->name = malloc(length + 1); /* no name is longer than the source */
    if (result->name == NULL) {
        return fail(result, ZY_SEMANTIC_NO_MEMORY, spec->span);
    }
    return analyze_function(result, NULL, module, 0);
}

const ZySemanticFunction *zy_semantic_function(const ZySemantic *semantic,
                                               const ZyAstNode *node)
{
    /* shortcut: linear search, index by node if huge modules get slow. */
    for (size_t i = 0; i < semantic->count; i++) {
        if (semantic->functions[i].node == node) {
            return &semantic->functions[i];
        }
    }
    return NULL;
}

void zy_semantic_free(ZySemantic *semantic)
{
    for (size_t i = 0; i < semantic->count; i++) {
        zy_scope_free(semantic->functions[i].scope);
    }
    free(semantic->functions);
    free(semantic->name);
    *semantic = (ZySemantic){0};
}
