#include "zyron/semantic.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* LANGUAGE_SPEC.md, section 14 */
static const char *const builtins[] = {"show", "iter",  "next", "span", "input", "cancel",
                                       "len",  "type", "whole", "real", "text"};

static const char *name_text(ZySemantic *semantic, ZySourceSpan span)
{
    size_t size = span.end - span.begin;
    memcpy(semantic->name, semantic->source + span.begin, size);
    semantic->name[size] = '\0';
    return semantic->name;
}

ZyNameRef zy_semantic_resolve(ZySemantic *semantic, ZyScope *scope, ZySourceSpan name)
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
                             ZySourceSpan span)
{
    semantic->error = span;
    return status;
}

static ZySemanticStatus declare(ZySemantic *semantic, ZyScope *scope,
                                ZySourceSpan name, bool sealed)
{
    const char *text = name_text(semantic, name);
    int slot = sealed ? zy_scope_declare_sealed(scope, text)
                      : zy_scope_declare(scope, text);
    if (slot >= 0) {
        return ZY_SEMANTIC_OK;
    }
    if (slot != ZY_SCOPE_SEALED) {
        return fail(semantic, ZY_SEMANTIC_NO_MEMORY, name);
    }
    return fail(semantic,
                sealed ? ZY_SEMANTIC_SEAL_DECLARED : ZY_SEMANTIC_SEALED_REASSIGNED,
                name);
}

static ZyAstList statements_of(const ZyAstNode *block)
{
    return zy_ast_view(block)->as.children;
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
            /* a[i] = 1 and a.b = 1 change an object, they bind no name. */
            const ZyAstSpec *target = zy_ast_view(spec->as.assign.target);
            if (target->kind == ZY_AST_NAME) {
                status = declare(semantic, scope, target->span,
                                 spec->as.assign.is_sealed);
            }
        } else if (spec->kind == ZY_AST_FUNC) {
            status = declare(semantic, scope, spec->as.func.name, false);
        } else if (spec->kind == ZY_AST_BLUEPRINT) {
            status = declare(semantic, scope, spec->as.blueprint.name, false);
        } else if (spec->kind == ZY_AST_USE) {
            status = declare(semantic, scope, spec->as.module_name, false);
        } else if (spec->kind == ZY_AST_CYCLE) {
            status = declare(semantic, scope, spec->as.cycle.name, false);
            if (status == ZY_SEMANTIC_OK) {
                status = declare_all(semantic, scope, statements_of(spec->as.cycle.body),
                                     depth + 1);
            }
        } else if (spec->kind == ZY_AST_UNTIL) {
            status = declare_all(semantic, scope, statements_of(spec->as.until.body),
                                 depth + 1);
        } else if (spec->kind == ZY_AST_WHEN) {
            status = declare_all(semantic, scope, statements_of(spec->as.when.body),
                                 depth + 1);
            if (status == ZY_SEMANTIC_OK) { /* each maybe is a WHEN too */
                status = declare_all(semantic, scope, spec->as.when.maybe, depth + 1);
            }
            if (status == ZY_SEMANTIC_OK && spec->as.when.else_body != NULL) {
                status = declare_all(semantic, scope,
                                     statements_of(spec->as.when.else_body), depth + 1);
            }
        } else if (spec->kind == ZY_AST_ATTEMPT) {
            const ZyAstNode *blocks[] = {spec->as.attempt.body, spec->as.attempt.rescue,
                                         spec->as.attempt.ensure};
            for (size_t b = 0; b < 3 && status == ZY_SEMANTIC_OK; b++) {
                if (blocks[b] != NULL) {
                    status = declare_all(semantic, scope, statements_of(blocks[b]),
                                         depth + 1);
                }
            }
        }
        if (status != ZY_SEMANTIC_OK) {
            return status;
        }
    }
    return ZY_SEMANTIC_OK;
}

/* Where a statement is, inside its own function. */
enum { IN_CYCLE = 1, IN_ENSURE = 2 };

static ZySemanticStatus visit(ZySemantic *semantic, size_t function,
                              const ZyAstNode *node, unsigned place, int depth);

static ZySemanticStatus visit_all(ZySemantic *semantic, size_t function,
                                  ZyAstList list, unsigned place, int depth)
{
    ZySemanticStatus status = ZY_SEMANTIC_OK;
    for (size_t i = 0; i < list.count && status == ZY_SEMANTIC_OK; i++) {
        status = visit(semantic, function, list.items[i], place, depth);
    }
    return status;
}

/* node is a FUNC, or the MODULE when parent is NULL. */
static ZySemanticStatus analyze_function(ZySemantic *semantic, ZyScope *parent,
                                         const ZyAstNode *node, int depth)
{
    const ZyAstSpec *spec = zy_ast_view(node);
    if (semantic->count == semantic->capacity) {
        size_t capacity = zy_next_capacity(semantic->capacity, 8,
                                           sizeof(*semantic->functions));
        if (capacity == 0) {
            return fail(semantic, ZY_SEMANTIC_NO_MEMORY, spec->span);
        }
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
            ZySourceSpan name = zy_ast_view(params.items[i])->span;
            if (zy_scope_find(scope, name_text(semantic, name)) != -1) {
                return fail(semantic, ZY_SEMANTIC_DUPLICATE_PARAM, name);
            }
            ZySemanticStatus status = declare(semantic, scope, name, false);
            if (status != ZY_SEMANTIC_OK) {
                return status;
            }
        }
        semantic->functions[index].arity = params.count;
        statements = statements_of(spec->as.func.body);
    }

    ZySemanticStatus status = declare_all(semantic, scope, statements, depth);
    return status == ZY_SEMANTIC_OK
               ? visit_all(semantic, index, statements, 0, depth + 1)
               : status;
}

static bool takes_this(ZySemantic *semantic, const ZyAstSpec *method)
{
    ZyAstList params = method->as.func.params;
    return params.count > 0 &&
           strcmp(name_text(semantic, zy_ast_view(params.items[0])->span), "this") == 0;
}

/* Methods and fields belong to the class: their names are not declared in the scope. */
static ZySemanticStatus visit_blueprint(ZySemantic *semantic, size_t function,
                                        const ZyAstSpec *spec, int depth)
{
    ZySemanticStatus status =
        visit_all(semantic, function, spec->as.blueprint.bases, 0, depth);
    if (status == ZY_SEMANTIC_OK && spec->as.blueprint.meta != NULL) {
        status = visit(semantic, function, spec->as.blueprint.meta, 0, depth);
    }
    ZyAstList body = statements_of(spec->as.blueprint.body);
    for (size_t i = 0; i < body.count && status == ZY_SEMANTIC_OK; i++) {
        const ZyAstSpec *item = zy_ast_view(body.items[i]);
        if (item->kind == ZY_AST_FUNC && !takes_this(semantic, item)) {
            return fail(semantic, ZY_SEMANTIC_METHOD_THIS, item->as.func.name);
        }
        if (item->kind == ZY_AST_ASSIGN && !item->as.assign.is_sealed &&
            zy_ast_view(item->as.assign.target)->kind == ZY_AST_NAME) {
            status = visit(semantic, function, item->as.assign.value, 0, depth);
        } else if (item->kind == ZY_AST_FUNC || item->kind == ZY_AST_NULL) {
            status = visit(semantic, function, body.items[i], 0, depth);
        } else {
            status = fail(semantic, ZY_SEMANTIC_BLUEPRINT_BODY, item->span);
        }
    }
    return status;
}

/* For stop and skip. */
static ZySemanticStatus leave_cycle(ZySemantic *semantic, unsigned place,
                                    ZySemanticStatus outside, ZySourceSpan span)
{
    if (place & IN_CYCLE) {
        return ZY_SEMANTIC_OK;
    }
    return fail(semantic, place & IN_ENSURE ? ZY_SEMANTIC_LEAVES_ENSURE : outside, span);
}

static ZySemanticStatus visit(ZySemantic *semantic, size_t function,
                              const ZyAstNode *node, unsigned place, int depth)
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
    case ZY_AST_NULL:
    case ZY_AST_USE:
        return ZY_SEMANTIC_OK;
    case ZY_AST_UNARY:
        return visit(semantic, function, spec->as.unary.operand, place, depth + 1);
    case ZY_AST_BINARY:
        status = visit(semantic, function, spec->as.binary.left, place, depth + 1);
        return status == ZY_SEMANTIC_OK
                   ? visit(semantic, function, spec->as.binary.right, place, depth + 1)
                   : status;
    case ZY_AST_CALL:
        status = visit(semantic, function, spec->as.call.callee, place, depth + 1);
        return status == ZY_SEMANTIC_OK
                   ? visit_all(semantic, function, spec->as.call.args, place, depth + 1)
                   : status;
    case ZY_AST_INDEX:
        status = visit(semantic, function, spec->as.index.object, place, depth + 1);
        return status == ZY_SEMANTIC_OK
                   ? visit(semantic, function, spec->as.index.index, place, depth + 1)
                   : status;
    case ZY_AST_MEMBER:
        return visit(semantic, function, spec->as.member.object, place, depth + 1);
    case ZY_AST_ASSIGN:
        /* A NAME target is already declared, so this only checks a[i] and a.b. */
        status = visit(semantic, function, spec->as.assign.target, place, depth + 1);
        if (status != ZY_SEMANTIC_OK) {
            return status;
        }
        return visit(semantic, function, spec->as.assign.value, place, depth + 1);
    case ZY_AST_LIST:
    case ZY_AST_BLOCK:
    case ZY_AST_MODULE:
        return visit_all(semantic, function, spec->as.children, place, depth + 1);
    case ZY_AST_CYCLE:
        status = visit(semantic, function, spec->as.cycle.source, place, depth + 1);
        return status == ZY_SEMANTIC_OK
                   ? visit(semantic, function, spec->as.cycle.body, place | IN_CYCLE, depth + 1)
                   : status;
    case ZY_AST_UNTIL:
        status = visit(semantic, function, spec->as.until.condition, place, depth + 1);
        return status == ZY_SEMANTIC_OK
                   ? visit(semantic, function, spec->as.until.body, place | IN_CYCLE, depth + 1)
                   : status;
    case ZY_AST_WHEN:
        status = visit(semantic, function, spec->as.when.condition, place, depth + 1);
        if (status == ZY_SEMANTIC_OK) {
            status = visit(semantic, function, spec->as.when.body, place, depth + 1);
        }
        if (status == ZY_SEMANTIC_OK) {
            status = visit_all(semantic, function, spec->as.when.maybe, place, depth + 1);
        }
        return status == ZY_SEMANTIC_OK && spec->as.when.else_body != NULL
                   ? visit(semantic, function, spec->as.when.else_body, place, depth + 1)
                   : status;
    case ZY_AST_ATTEMPT:
        status = visit(semantic, function, spec->as.attempt.body, place, depth + 1);
        if (status == ZY_SEMANTIC_OK && spec->as.attempt.rescue != NULL) {
            status = visit(semantic, function, spec->as.attempt.rescue, place, depth + 1);
        }
        /* A cycle around the statement cannot be left from ensure. */
        return status == ZY_SEMANTIC_OK && spec->as.attempt.ensure != NULL
                   ? visit(semantic, function, spec->as.attempt.ensure, IN_ENSURE, depth + 1)
                   : status;
    case ZY_AST_BLUEPRINT:
        return visit_blueprint(semantic, function, spec, depth + 1);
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
        if (spec->kind == ZY_AST_GIVE && (place & IN_ENSURE)) {
            return fail(semantic, ZY_SEMANTIC_LEAVES_ENSURE, spec->span);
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
        return visit(semantic, function, spec->as.single.expr, place, depth + 1);
    case ZY_AST_EXPR_STMT:
    case ZY_AST_TRIGGER:
        return visit(semantic, function, spec->as.single.expr, place, depth + 1);
    case ZY_AST_STOP:
        return leave_cycle(semantic, place, ZY_SEMANTIC_STOP_OUTSIDE_CYCLE, spec->span);
    case ZY_AST_SKIP:
        return leave_cycle(semantic, place, ZY_SEMANTIC_SKIP_OUTSIDE_CYCLE, spec->span);
    }
    return fail(semantic, ZY_SEMANTIC_BAD_INPUT, spec->span);
}

ZySemanticStatus zy_semantic_analyze(ZySemantic *result,
                                     const ZyAstNode *module,
                                     const char *source, size_t length)
{
    if (source == NULL && length == 0) {
        source = "";
    }
    *result = (ZySemantic){.source = source};
    const ZyAstSpec *spec = zy_ast_view(module);
    /* The factory keeps every span inside the module, so this covers them all. */
    if (spec == NULL || spec->kind != ZY_AST_MODULE || spec->span.end != length ||
        source == NULL) {
        return ZY_SEMANTIC_BAD_INPUT;
    }
    /* No name is longer than the source. */
    result->name = length < SIZE_MAX ? malloc(length + 1) : NULL;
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
