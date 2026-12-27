#include "ast.h"

#include <stdint.h>
#include <string.h>

struct ZyAstNode {
    const ZyAstArena *owner;
    ZyAstSpec spec;
    const ZyAstNode *items[];
};

typedef enum {
    ZY_CHILD_EXPR, ZY_CHILD_STMT, ZY_CHILD_NAME, ZY_CHILD_BLOCK,
    ZY_CHILD_TARGET, ZY_CHILD_MAYBE, ZY_CHILD_PARAM
} ZyChildRole;

static bool zy_contains(ZySourceSpan parent, ZySourceSpan part)
{
    return part.file_id == parent.file_id && parent.begin <= part.begin &&
           part.begin <= part.end && part.end <= parent.end;
}

static bool zy_token_span(ZySourceSpan parent, ZySourceSpan token)
{
    return token.begin < token.end && zy_contains(parent, token);
}

static bool zy_span_absent(ZySourceSpan span)
{
    return span.file_id == 0 && span.begin == 0 && span.end == 0;
}

static bool zy_child(const ZyAstArena *arena, ZySourceSpan parent,
                     const ZyAstNode *child, ZyChildRole role)
{
    if (!child || child->owner != arena || !zy_contains(parent, child->spec.span)) {
        return false;
    }
    ZyAstKind kind = child->spec.kind;
    if (kind == ZY_AST_NAME && !zy_span_absent(child->spec.as.name.type_name)) {
        ZySourceSpan element = child->spec.as.name.element_type;
        return role == ZY_CHILD_PARAM &&
               zy_token_span(parent, child->spec.as.name.type_name) &&
               (zy_span_absent(element) || zy_token_span(parent, element));
    }
    switch (role) {
    case ZY_CHILD_EXPR:
        return kind == ZY_AST_NAME || kind == ZY_AST_LITERAL ||
               kind == ZY_AST_UNARY || kind == ZY_AST_BINARY || kind == ZY_AST_CALL ||
               kind == ZY_AST_INDEX || kind == ZY_AST_SLICE || kind == ZY_AST_MEMBER ||
               kind == ZY_AST_LIST || kind == ZY_AST_TUPLE || kind == ZY_AST_MAP ||
               kind == ZY_AST_SET;
    case ZY_CHILD_STMT:
        return kind == ZY_AST_ASSIGN || kind == ZY_AST_EXPR_STMT ||
               kind == ZY_AST_CYCLE || kind == ZY_AST_FUNC || kind == ZY_AST_EMIT ||
               kind == ZY_AST_STOP || kind == ZY_AST_SKIP || kind == ZY_AST_USE ||
               kind == ZY_AST_GIVE || kind == ZY_AST_WHEN || kind == ZY_AST_UNTIL ||
               kind == ZY_AST_NULL || kind == ZY_AST_BLUEPRINT ||
               kind == ZY_AST_ATTEMPT || kind == ZY_AST_TRIGGER;
    case ZY_CHILD_NAME:
    case ZY_CHILD_PARAM:
        return kind == ZY_AST_NAME;
    case ZY_CHILD_BLOCK:
        return kind == ZY_AST_BLOCK;
    case ZY_CHILD_TARGET:
        return kind == ZY_AST_NAME || kind == ZY_AST_INDEX || kind == ZY_AST_MEMBER;
    case ZY_CHILD_MAYBE:
        return kind == ZY_AST_WHEN && child->spec.as.when.maybe.count == 0 &&
               !child->spec.as.when.else_body;
    }
    return false;
}

static bool zy_valid_assignment(const ZyAstArena *arena, const ZyAstSpec *spec)
{
    const ZyAstNode *target = spec->as.assign.target, *value = spec->as.assign.value;
    ZySourceSpan span = spec->span, type = spec->as.assign.type_name;
    ZySourceSpan op = spec->as.assign.compound_op, element = spec->as.assign.element_type;
    if (!zy_child(arena, span, target, ZY_CHILD_TARGET) ||
        !zy_child(arena, span, value, ZY_CHILD_EXPR)) {
        return false;
    }
    if (!zy_span_absent(element) &&
        (zy_span_absent(type) || !zy_token_span(span, element) || type.end >= element.begin ||
         element.end >= value->spec.span.begin)) return false;
    if (target->spec.kind == ZY_AST_NAME) {
        return zy_span_absent(op) &&
               (zy_span_absent(type) ||
                (zy_token_span(span, type) && target->spec.span.end < type.begin &&
                 type.end < value->spec.span.begin));
    }
    if (spec->as.assign.is_sealed || !zy_span_absent(type)) {
        return false;
    }
    /* Parser checks the spelling. Keep the entire token between the target
     * and RHS, so a binary expansion containing the target cannot be the RHS. */
    return zy_span_absent(op) ||
           (zy_token_span(span, op) && (op.end - op.begin == 2 || op.end - op.begin == 3) &&
            target->spec.span.end <= op.begin && op.end <= value->spec.span.begin);
}

static bool zy_valid_attempt(const ZyAstArena *arena, const ZyAstSpec *spec)
{
    const ZyAstNode *body = spec->as.attempt.body;
    const ZyAstNode *rescue = spec->as.attempt.rescue;
    const ZyAstNode *ensure = spec->as.attempt.ensure;
    if ((!rescue && !ensure) || !zy_child(arena, spec->span, body, ZY_CHILD_BLOCK)) {
        return false;
    }
    if (rescue && (!zy_child(arena, spec->span, rescue, ZY_CHILD_BLOCK) ||
                   rescue->spec.span.begin < body->spec.span.end)) {
        return false;
    }
    const ZyAstNode *previous = rescue ? rescue : body;
    return !ensure || (zy_child(arena, spec->span, ensure, ZY_CHILD_BLOCK) &&
                       previous->spec.span.end <= ensure->spec.span.begin);
}

/* Identify the one list, if any, in the local copy of the active variant. */
static bool zy_validate(const ZyAstArena *arena, ZyAstSpec *spec, ZyAstList **list)
{
    ZySourceSpan span = spec->span;
    if (span.begin > span.end || (spec->kind == ZY_AST_MODULE && span.begin != 0) ||
        (span.begin == span.end && spec->kind != ZY_AST_MODULE && spec->kind != ZY_AST_BLOCK)) {
        return false;
    }

    ZyChildRole role;
    switch (spec->kind) {
    case ZY_AST_NAME: {
        ZySourceSpan type = spec->as.name.type_name;
        ZySourceSpan element = spec->as.name.element_type;
        if (!zy_span_absent(element) &&
            (zy_span_absent(type) || element.file_id != span.file_id ||
             type.end >= element.begin || element.begin >= element.end)) return false;
        return zy_span_absent(type) || (type.file_id == span.file_id &&
                                       span.end < type.begin && type.begin < type.end);
    }
    case ZY_AST_LITERAL:
    case ZY_AST_STOP:
    case ZY_AST_SKIP:
    case ZY_AST_NULL:
        return true;
    case ZY_AST_UNARY:
        return zy_token_span(span, spec->as.unary.op) &&
               zy_child(arena, span, spec->as.unary.operand, ZY_CHILD_EXPR);
    case ZY_AST_BINARY:
        return zy_token_span(span, spec->as.binary.op) &&
               (spec->as.binary.code == ZY_AST_OP_TOKEN ||
                spec->as.binary.code == ZY_AST_OP_NOT_WITHIN) &&
               zy_child(arena, span, spec->as.binary.left, ZY_CHILD_EXPR) &&
               zy_child(arena, span, spec->as.binary.right, ZY_CHILD_EXPR);
    case ZY_AST_INDEX:
        return zy_child(arena, span, spec->as.index.object, ZY_CHILD_EXPR) &&
               zy_child(arena, span, spec->as.index.index, ZY_CHILD_EXPR);
    case ZY_AST_SLICE: {
        if (!zy_child(arena, span, spec->as.slice.object, ZY_CHILD_EXPR)) return false;
        const ZyAstNode *bounds[] = {spec->as.slice.start, spec->as.slice.stop, spec->as.slice.step};
        size_t previous = spec->as.slice.object->spec.span.end;
        for (size_t i = 0; i < 3; i++) {
            if (!bounds[i]) continue;
            if (!zy_child(arena, span, bounds[i], ZY_CHILD_EXPR) ||
                bounds[i]->spec.span.begin <= previous || bounds[i]->spec.span.end >= span.end)
                return false;
            previous = bounds[i]->spec.span.end;
        }
        return span.end - spec->as.slice.object->spec.span.end >= 3;
    }
    case ZY_AST_MEMBER:
        return zy_child(arena, span, spec->as.member.object, ZY_CHILD_EXPR) &&
               zy_token_span(span, spec->as.member.name);
    case ZY_AST_ASSIGN:
        return zy_valid_assignment(arena, spec);
    case ZY_AST_EXPR_STMT:
    case ZY_AST_EMIT:
    case ZY_AST_GIVE:
    case ZY_AST_TRIGGER:
        return zy_child(arena, span, spec->as.single.expr, ZY_CHILD_EXPR);
    case ZY_AST_ATTEMPT:
        return zy_valid_attempt(arena, spec);
    case ZY_AST_WHEN:
        if (!zy_child(arena, span, spec->as.when.condition, ZY_CHILD_EXPR) ||
            !zy_child(arena, span, spec->as.when.body, ZY_CHILD_BLOCK) ||
            (spec->as.when.else_body &&
             !zy_child(arena, span, spec->as.when.else_body, ZY_CHILD_BLOCK))) {
            return false;
        }
        *list = &spec->as.when.maybe;
        role = ZY_CHILD_MAYBE;
        break;
    case ZY_AST_UNTIL:
        return zy_child(arena, span, spec->as.until.condition, ZY_CHILD_EXPR) &&
               zy_child(arena, span, spec->as.until.body, ZY_CHILD_BLOCK);
    case ZY_AST_CYCLE:
        return zy_token_span(span, spec->as.cycle.name) &&
               zy_child(arena, span, spec->as.cycle.source, ZY_CHILD_EXPR) &&
               zy_child(arena, span, spec->as.cycle.body, ZY_CHILD_BLOCK);
    case ZY_AST_USE:
        return zy_token_span(span, spec->as.module_name);
    case ZY_AST_LIST:
    case ZY_AST_TUPLE:
    case ZY_AST_MAP:
    case ZY_AST_SET:
        if (span.end - span.begin < 2 ||
            (spec->kind == ZY_AST_MAP && spec->as.children.count % 2 != 0)) {
            return false;
        }
        *list = &spec->as.children;
        role = ZY_CHILD_EXPR;
        break;
    case ZY_AST_CALL:
        if (!zy_child(arena, span, spec->as.call.callee, ZY_CHILD_EXPR)) {
            return false;
        }
        *list = &spec->as.call.args;
        role = ZY_CHILD_EXPR;
        break;
    case ZY_AST_FUNC:
        if (!zy_token_span(span, spec->as.func.name) ||
            !zy_child(arena, span, spec->as.func.body, ZY_CHILD_BLOCK)) {
            return false;
        }
        *list = &spec->as.func.params;
        role = ZY_CHILD_PARAM;
        break;
    case ZY_AST_BLUEPRINT: {
        const ZyAstNode *meta = spec->as.blueprint.meta;
        if (!zy_token_span(span, spec->as.blueprint.name) ||
            !zy_child(arena, span, spec->as.blueprint.body, ZY_CHILD_BLOCK) ||
            (meta && (!zy_child(arena, span, meta, ZY_CHILD_NAME) ||
                      meta->spec.span.begin <= spec->as.blueprint.name.end ||
                      meta->spec.span.end >= spec->as.blueprint.body->spec.span.begin))) {
            return false;
        }
        *list = &spec->as.blueprint.bases;
        role = ZY_CHILD_NAME;
        break;
    }
    case ZY_AST_BLOCK:
    case ZY_AST_MODULE:
        *list = &spec->as.children;
        role = ZY_CHILD_STMT;
        break;
    default:
        return false;
    }

    /* Reject an impossible size before reading any element of the array. */
    const ZyAstList *children = *list;
    if (children->count > (SIZE_MAX - sizeof(ZyAstNode)) / sizeof(*children->items) ||
        (children->count && !children->items)) {
        return false;
    }
    for (size_t i = 0; i < children->count; ++i) {
        if (!zy_child(arena, span, children->items[i], role)) {
            return false;
        }
        if (spec->kind == ZY_AST_BLUEPRINT && spec->as.blueprint.meta) {
            size_t previous = i ? children->items[i - 1]->spec.span.end
                                : spec->as.blueprint.name.end;
            ZySourceSpan base = children->items[i]->spec.span;
            if (base.begin <= previous || base.end >= spec->as.blueprint.meta->spec.span.begin) {
                return false;
            }
        }
        if (role == ZY_CHILD_EXPR && spec->kind != ZY_AST_CALL) {
            /* Leave room for delimiters and a comma or colon between elements. */
            size_t previous = i ? children->items[i - 1]->spec.span.end : span.begin;
            ZySourceSpan item = children->items[i]->spec.span;
            if (item.begin <= previous || item.end >= span.end) {
                return false;
            }
        }
        if (role == ZY_CHILD_PARAM) {
            /* A type ends before the next parameter or the function body. */
            const ZyAstSpec *param = &children->items[i]->spec;
            ZySourceSpan type = param->as.name.element_type.end
                ? param->as.name.element_type : param->as.name.type_name;
            if (!zy_span_absent(type) && (param->span.begin <= spec->as.func.name.end ||
                                          type.end >= spec->as.func.body->spec.span.begin)) {
                return false;
            }
            if (i) {
                const ZyAstSpec *previous = &children->items[i - 1]->spec;
                if (previous->as.name.type_name.end > param->span.begin ||
                    previous->as.name.element_type.end > param->span.begin) return false;
            }
        }
    }
    return true;
}

ZyAstStatus zy_ast_make(ZyAstArena *arena, const ZyAstSpec *spec,
                        const ZyAstNode **out)
{
    if (!out) {
        return ZY_AST_BAD_INPUT;
    }
    if (!arena || !spec) {
        *out = NULL;
        return ZY_AST_BAD_INPUT;
    }
    ZyAstSpec copy = *spec;
    ZyAstList *list = NULL;
    if (!zy_validate(arena, &copy, &list)) {
        *out = NULL;
        return ZY_AST_BAD_INPUT;
    }

    /* Store the node and all its references in one allocation. */
    size_t bytes = list ? list->count * sizeof(*list->items) : 0;
    ZyAstNode *node = zy_arena_alloc(arena, sizeof(*node) + bytes);
    if (!node) {
        *out = NULL;
        return ZY_AST_OOM;
    }
    if (list) {
        if (bytes) {
            memcpy(node->items, list->items, bytes);
        }
        list->items = bytes ? node->items : NULL;
    }
    node->owner = arena;
    node->spec = copy;
    *out = node;
    return ZY_AST_OK;
}

const ZyAstSpec *zy_ast_view(const ZyAstNode *node)
{
    return node ? &node->spec : NULL;
}
