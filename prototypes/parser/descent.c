#include "descent.h"
#include "parser_internal.h"
#include <string.h>

static Node *statement(Parser *p, unsigned depth);

static bool layout(Parser *p, ZyTokenKind kind, const char *message)
{
    if (peek(p).kind != kind) {
        zy_parser_fail(p, message);
        return false;
    }
    zy_parser_advance(p);
    return true;
}

static Node *sequence(Parser *p, ZyAstSpec spec, unsigned depth)
{
    NodeList children = {0};
    Node *result = NULL;
    bool block = spec.kind == ZY_AST_BLOCK;
    ZyTokenKind end = block ? ZY_T_DEDENT : ZY_T_EOF;
    while (peek(p).kind != end) {
        if (!zy_parser_append(p, &children, statement(p, depth))) goto done;
    }
    if (block) {
        if (!children.count) {
            zy_parser_fail(p, "empty block");
            goto done;
        }
        spec.span.end = p->end;
        zy_parser_advance(p);
    }
    spec.as.children = list_view(children);
    result = zy_parser_make(p, spec);
done:
    free(children.items);
    return result;
}

static Node *block(Parser *p, unsigned depth)
{
    if (depth >= 48) return zy_parser_fail(p, "block nesting limit");
    if (!zy_parser_expect(p, ZY_D_COLON, "expected colon") ||
        !layout(p, ZY_T_NEWLINE, "expected newline") ||
        !layout(p, ZY_T_INDENT, "expected indent")) return NULL;
    return sequence(p, (ZyAstSpec){.kind = ZY_AST_BLOCK, .span = peek(p).span}, depth + 1);
}

static bool condition_body(Parser *p, ZyAstSpec *spec, unsigned depth)
{
    spec->as.when.condition = zy_parser_expression(p, 0, 0);
    if (!spec->as.when.condition) return false;
    spec->as.when.body = block(p, depth);
    spec->span.end = p->end;
    return spec->as.when.body != NULL;
}

static Node *conditional(Parser *p, ZyAstSpec spec, unsigned depth)
{
    if (!condition_body(p, &spec, depth)) return NULL;
    NodeList arms = {0};
    Node *result = NULL;
    while (peek(p).code == ZY_KW_MAYBE) {
        ZyAstSpec arm = {.kind = ZY_AST_WHEN, .span = zy_parser_advance(p).span};
        if (!condition_body(p, &arm, depth) || !zy_parser_append(p, &arms, zy_parser_make(p, arm))) goto done;
    }
    if (peek(p).code == ZY_KW_ELSE) {
        zy_parser_advance(p);
        spec.as.when.else_body = block(p, depth);
        if (!spec.as.when.else_body) goto done;
    }
    spec.span.end = p->end;
    spec.as.when.maybe = list_view(arms);
    result = zy_parser_make(p, spec);
done:
    free(arms.items);
    return result;
}

static Node *attempt(Parser *p, ZyAstSpec spec, unsigned depth)
{
    spec.as.attempt.body = block(p, depth);
    if (!spec.as.attempt.body) return NULL;
    if (peek(p).code == ZY_KW_RESCUE) {
        zy_parser_advance(p);
        spec.as.attempt.rescue = block(p, depth);
        if (!spec.as.attempt.rescue) return NULL;
    }
    if (peek(p).code == ZY_KW_ENSURE) {
        zy_parser_advance(p);
        spec.as.attempt.ensure = block(p, depth);
        if (!spec.as.attempt.ensure) return NULL;
    }
    if (!spec.as.attempt.rescue && !spec.as.attempt.ensure)
        return zy_parser_fail(p, "expected rescue or ensure");
    spec.span.end = p->end;
    return zy_parser_make(p, spec);
}

/* Parse one optional type argument. Semantic analysis resolves both names. */
static bool annotation(Parser *p, ZySourceSpan *type_name, ZySourceSpan *element_type)
{
    if (peek(p).code != ZY_D_COLON) return true;
    zy_parser_advance(p);
    /* nil is both a value keyword and a type name. */
    if (peek(p).kind != ZY_T_NAME && peek(p).code != ZY_KW_NIL) {
        zy_parser_fail(p, "expected type name");
        return false;
    }
    *type_name = zy_parser_advance(p).span;
    if (peek(p).code != ZY_D_LBRACKET) return true;
    zy_parser_advance(p);
    if (peek(p).kind != ZY_T_NAME && peek(p).code != ZY_KW_NIL) {
        zy_parser_fail(p, "expected element type");
        return false;
    }
    *element_type = zy_parser_advance(p).span;
    return zy_parser_expect(p, ZY_D_RBRACKET, "expected ] after element type");
}

static bool name_list(Parser *p, NodeList *names, bool params, Node **meta)
{
    zy_parser_advance(p); /* Opening parenthesis. */
    if (peek(p).code != ZY_D_RPAREN) {
        for (;;) {
            ZyToken t = peek(p);
            if (!params && t.kind == ZY_T_NAME &&
                zy_tokens_peek(p->stream, 1).code == ZY_OP_ASSIGN) {
                if (*meta) { zy_parser_fail(p, "duplicate meta clause"); return false; }
                ZySourceSpan spelling = t.span;
                if (spelling.end - spelling.begin != 4 ||
                    memcmp(p->source + spelling.begin, "meta", 4) != 0)
                    { zy_parser_fail(p, "expected base name or meta=Name"); return false; }
                zy_parser_advance(p);
                zy_parser_advance(p);
                if (peek(p).kind != ZY_T_NAME)
                    { zy_parser_fail(p, "expected metaclass name"); return false; }
                ZyAstSpec meta_spec = {.kind = ZY_AST_NAME, .span = zy_parser_advance(p).span};
                *meta = zy_parser_make(p, meta_spec);
                if (!*meta) return false;
                if (peek(p).code == ZY_D_COMMA) {
                    zy_parser_advance(p);
                    ZyToken following = peek(p);
                    if (following.kind == ZY_T_NAME &&
                        zy_tokens_peek(p->stream, 1).code == ZY_OP_ASSIGN &&
                        following.span.end - following.span.begin == 4 &&
                        memcmp(p->source + following.span.begin, "meta", 4) == 0)
                        { zy_parser_fail(p, "duplicate meta clause"); return false; }
                    { zy_parser_fail(p, "meta clause must be last"); return false; }
                }
                break;
            }
            /* Semantic checks the receiver in the context of its blueprint. */
            bool receiver = params && t.code == ZY_KW_THIS;
            if (t.kind != ZY_T_NAME && !receiver) {
                zy_parser_fail(p, params ? "expected parameter name" : "expected base name");
                return false;
            }
            ZyAstSpec name = {.kind = ZY_AST_NAME, .span = zy_parser_advance(p).span};
            if (params && !annotation(p, &name.as.name.type_name, &name.as.name.element_type))
                return false;
            if (!zy_parser_append(p, names, zy_parser_make(p, name))) return false;
            if (peek(p).code != ZY_D_COMMA) break;
            zy_parser_advance(p);
        }
    }
    return zy_parser_expect(p, ZY_D_RPAREN, "expected )");
}

static Node *declaration(Parser *p, ZyAstSpec spec, unsigned depth)
{
    bool func = spec.kind == ZY_AST_FUNC;
    if (peek(p).kind != ZY_T_NAME)
        return zy_parser_fail(p, func ? "expected function name" : "expected blueprint name");
    ZySourceSpan name = zy_parser_advance(p).span;
    NodeList names = {0};
    Node *meta = NULL;
    Node *result = NULL;
    if (peek(p).code == ZY_D_LPAREN) {
        if (!name_list(p, &names, func, &meta)) goto done;
    } else if (func) {
        return zy_parser_fail(p, "expected (");
    }
    if (!func && names.count > 1) {
        zy_parser_fail(p, "blueprint supports at most one base");
        goto done;
    }
    Node *body = block(p, depth);
    if (!body) goto done;
    if (func) {
        spec.as.func.name = name;
        spec.as.func.params = list_view(names);
        spec.as.func.body = body;
    } else {
        spec.as.blueprint.name = name;
        spec.as.blueprint.bases = list_view(names);
        spec.as.blueprint.body = body;
        spec.as.blueprint.meta = meta;
    }
    spec.span.end = p->end;
    result = zy_parser_make(p, spec);
done:
    free(names.items);
    return result;
}

static bool arithmetic_assignment(ZyTokenCode code)
{
    switch (code) {
    case ZY_OP_PLUS_ASSIGN: case ZY_OP_MINUS_ASSIGN: case ZY_OP_STAR_ASSIGN:
    case ZY_OP_SLASH_ASSIGN: case ZY_OP_FLOOR_ASSIGN: case ZY_OP_PERCENT_ASSIGN:
    case ZY_OP_POWER_ASSIGN: return true;
    default: return false;
    }
}

static Node *simple(Parser *p, ZyAstSpec spec, bool sealed)
{
    ZySourceSpan binary_op = {0};
    if (sealed) {
        if (peek(p).kind != ZY_T_NAME) return zy_parser_fail(p, "expected sealed name");
        spec.as.assign.target = zy_parser_make(p, (ZyAstSpec){.kind = ZY_AST_NAME, .span = zy_parser_advance(p).span});
        if (!spec.as.assign.target ||
            !annotation(p, &spec.as.assign.type_name, &spec.as.assign.element_type) ||
            !zy_parser_expect(p, ZY_OP_ASSIGN, "expected =")) return NULL;
        spec.as.assign.is_sealed = true;
    } else {
        Node *lhs = zy_parser_expression(p, 0, 0);
        if (!lhs) return NULL;
        ZyToken op = peek(p);
        bool compound = arithmetic_assignment(op.code);
        bool annotated = op.code == ZY_D_COLON;
        if (op.code != ZY_OP_ASSIGN && !compound && !annotated) {
            spec.kind = ZY_AST_EXPR_STMT;
            spec.as.single.expr = lhs;
        } else {
            ZyAstKind kind = zy_ast_view(lhs)->kind;
            if (annotated && kind != ZY_AST_NAME)
                return zy_parser_fail(p, "only a name can have a type");
            if (kind != ZY_AST_NAME && kind != ZY_AST_MEMBER && kind != ZY_AST_INDEX) {
                zy_parser_fail(p, "invalid assignment target");
                p->result.span = zy_ast_view(lhs)->span;
                return NULL;
            }
            if (compound) {
                if (kind == ZY_AST_NAME) {
                    binary_op = op.span;
                    binary_op.end--;
                } else {
                    spec.as.assign.compound_op = op.span;
                }
            }
            if (annotated) {
                if (!annotation(p, &spec.as.assign.type_name, &spec.as.assign.element_type) ||
                    !zy_parser_expect(p, ZY_OP_ASSIGN, "expected =")) return NULL;
            } else {
                zy_parser_advance(p);
            }
            spec.as.assign.target = lhs;
        }
    }
    if (spec.kind == ZY_AST_ASSIGN) {
        spec.as.assign.value = zy_parser_expression(p, 0, 0);
        if (!spec.as.assign.value) return NULL;
        if (binary_op.end) {
            ZyAstSpec binary = {.kind = ZY_AST_BINARY, .span = spec.span};
            binary.span.end = p->end;
            binary.as.binary.op = binary_op;
            binary.as.binary.left = spec.as.assign.target;
            binary.as.binary.right = spec.as.assign.value;
            spec.as.assign.value = zy_parser_make(p, binary);
            if (!spec.as.assign.value) return NULL;
        }
    }
    spec.span.end = p->end;
    return layout(p, ZY_T_NEWLINE, "expected newline") ? zy_parser_make(p, spec) : NULL;
}

static Node *statement(Parser *p, unsigned depth)
{
    ZyToken t = peek(p);
    ZyAstSpec spec = {.span = t.span};
    switch (t.code) {
    case ZY_KW_BLUEPRINT: spec.kind = ZY_AST_BLUEPRINT; break;
    case ZY_KW_ASYNC:
        zy_parser_advance(p);
        if (peek(p).code != ZY_KW_FUNC) return zy_parser_fail(p, "expected func after async");
        spec.kind = ZY_AST_FUNC;
        spec.as.func.is_async = true;
        break;
    case ZY_KW_FUNC: spec.kind = ZY_AST_FUNC; break;
    case ZY_KW_WHEN: spec.kind = ZY_AST_WHEN; break;
    case ZY_KW_UNTIL: spec.kind = ZY_AST_UNTIL; break;
    case ZY_KW_CYCLE: spec.kind = ZY_AST_CYCLE; break;
    case ZY_KW_USE: spec.kind = ZY_AST_USE; break;
    case ZY_KW_GIVE: spec.kind = ZY_AST_GIVE; break;
    case ZY_KW_EMIT: spec.kind = ZY_AST_EMIT; break;
    case ZY_KW_STOP: spec.kind = ZY_AST_STOP; break;
    case ZY_KW_SKIP: spec.kind = ZY_AST_SKIP; break;
    case ZY_KW_ATTEMPT: spec.kind = ZY_AST_ATTEMPT; break;
    case ZY_KW_TRIGGER: spec.kind = ZY_AST_TRIGGER; break;
    case ZY_KW_NULL: spec.kind = ZY_AST_NULL; break;
    default:
        spec.kind = ZY_AST_ASSIGN;
        if (t.code == ZY_KW_SEAL) zy_parser_advance(p);
        return simple(p, spec, t.code == ZY_KW_SEAL);
    }
    zy_parser_advance(p);
    switch (spec.kind) {
    case ZY_AST_BLUEPRINT:
    case ZY_AST_FUNC: return declaration(p, spec, depth);
    case ZY_AST_WHEN: return conditional(p, spec, depth);
    case ZY_AST_ATTEMPT: return attempt(p, spec, depth);
    case ZY_AST_CYCLE:
        if (peek(p).kind != ZY_T_NAME) return zy_parser_fail(p, "expected cycle variable");
        spec.as.cycle.name = zy_parser_advance(p).span;
        if (!zy_parser_expect(p, ZY_KW_WITHIN, "expected within")) return NULL;
        spec.as.cycle.source = zy_parser_expression(p, 0, 0);
        if (!spec.as.cycle.source) return NULL;
        spec.as.cycle.body = block(p, depth);
        if (!spec.as.cycle.body) return NULL;
        break;
    case ZY_AST_UNTIL:
        spec.as.until.condition = zy_parser_expression(p, 0, 0);
        if (!spec.as.until.condition) return NULL;
        spec.as.until.body = block(p, depth);
        if (!spec.as.until.body) return NULL;
        break;
    default:
        if (spec.kind == ZY_AST_EMIT || spec.kind == ZY_AST_GIVE || spec.kind == ZY_AST_TRIGGER) {
            spec.as.single.expr = zy_parser_expression(p, 0, 0);
            if (!spec.as.single.expr) return NULL;
        } else if (spec.kind == ZY_AST_USE) {
            if (peek(p).kind != ZY_T_NAME) return zy_parser_fail(p, "expected module name");
            spec.as.module_name = zy_parser_advance(p).span;
        }
        if (!layout(p, ZY_T_NEWLINE, "expected newline")) return NULL;
        break;
    }
    spec.span.end = p->end;
    return zy_parser_make(p, spec);
}

ZyParseResult zy_parse_program(ZySource source, ZyAstArena *arena)
{
    Parser p = {.arena = arena};
    if (!parser_open(&p, source)) return p.result;
    ZyAstSpec module = {.kind = ZY_AST_MODULE, .span = {source.file_id, 0, source.length}};
    p.result.root = sequence(&p, module, 0);
    zy_tokens_close(p.stream);
    return p.result;
}
