#include "parser_internal.h"

bool parser_open(Parser *p, ZySource source)
{
    p->source = source.bytes;
    ZyLexStatus status = p->arena ? zy_tokens_open(source, &p->stream) : ZY_LEX_BAD_ARGUMENT;
    if (status == ZY_LEX_READY) return true;
    p->result.error = status == ZY_LEX_OOM ? "out of memory" : "invalid input";
    p->result.span.file_id = source.file_id;
    return false;
}

ZyToken zy_parser_advance(Parser *p)
{
    ZyToken t = zy_tokens_advance(p->stream);
    if (t.kind != ZY_T_NEWLINE && t.kind != ZY_T_INDENT && t.kind != ZY_T_DEDENT &&
        t.kind != ZY_T_EOF) p->end = t.span.end;
    return t;
}

Node *zy_parser_fail(Parser *p, const char *message)
{
    if (!p->result.error) {
        ZyToken t = peek(p);
        p->result.error = t.kind == ZY_T_INVALID ? "invalid token" : message;
        p->result.lex_error = t.error;
        p->result.span = t.span;
    }
    return NULL;
}

Node *zy_parser_make(Parser *p, ZyAstSpec spec)
{
    Node *node;
    ZyAstStatus status = zy_ast_make(p->arena, &spec, &node);
    if (status == ZY_AST_OK) return node;
    p->result.error = status == ZY_AST_OOM ? "out of memory" : "invalid AST";
    p->result.span = spec.span;
    return NULL;
}

bool zy_parser_append(Parser *p, NodeList *list, Node *node)
{
    if (!node) return false;
    if (list->count == list->capacity) {
        size_t cap = list->capacity ? list->capacity * 2 : 4;
        if (cap <= list->capacity || cap > SIZE_MAX / sizeof(*list->items)) {
            zy_parser_fail(p, "list too large");
            return false;
        }
        Node **items = realloc(list->items, cap * sizeof(*items));
        if (!items) {
            zy_parser_fail(p, "out of memory");
            return false;
        }
        list->items = items;
        list->capacity = cap;
    }
    list->items[list->count++] = node;
    return true;
}

bool zy_parser_expect(Parser *p, ZyTokenCode code, const char *message)
{
    if (peek(p).code != code) {
        zy_parser_fail(p, message);
        return false;
    }
    zy_parser_advance(p);
    return true;
}

enum {
    BP_COALESCE = 1, BP_OR, BP_AND, BP_NOT, BP_COMPARE, BP_OR_BITS,
    BP_XOR, BP_AND_BITS, BP_SHIFT, BP_ADD, BP_MULTIPLY, BP_PREFIX, BP_POWER
};

static int binding_power(ZyTokenCode code)
{
    switch (code) {
    case ZY_OP_NIL_OR: return BP_COALESCE;
    case ZY_KW_OR: return BP_OR;
    case ZY_KW_AND: return BP_AND;
    case ZY_OP_EQ: case ZY_OP_NE: case ZY_OP_LT: case ZY_OP_LE:
    case ZY_OP_GT: case ZY_OP_GE: case ZY_KW_WITHIN: return BP_COMPARE;
    case ZY_OP_BIT_OR: return BP_OR_BITS;
    case ZY_OP_BIT_XOR: return BP_XOR;
    case ZY_OP_BIT_AND: return BP_AND_BITS;
    case ZY_KW_SHL: case ZY_KW_SHR: return BP_SHIFT;
    case ZY_OP_PLUS: case ZY_OP_MINUS: return BP_ADD;
    case ZY_OP_STAR: case ZY_OP_SLASH: case ZY_OP_FLOOR: case ZY_OP_PERCENT: return BP_MULTIPLY;
    case ZY_OP_POWER: return BP_POWER;
    default: return 0;
    }
}

static bool close_delimiter(Parser *p, ZyToken open, ZyTokenCode close, const char *message)
{
    if (zy_parser_expect(p, close, message)) return true;
    if (peek(p).kind == ZY_T_NEWLINE) p->result.span = open.span;
    return false;
}

/* One-item parentheses group an expression unless there is a comma.
 * An empty brace pair is a map. The first colon distinguishes nonempty
 * maps from sets, and all following entries must have the same form. */
static Node *collection(Parser *p, unsigned depth)
{
    ZyToken open = zy_parser_advance(p);
    ZyAstSpec spec = {.span = open.span};
    ZyTokenCode close;
    const char *message;
    if (open.code == ZY_D_LPAREN) {
        spec.kind = ZY_AST_TUPLE;
        close = ZY_D_RPAREN;
        message = "expected )";
    } else if (open.code == ZY_D_LBRACE) {
        spec.kind = ZY_AST_MAP;
        close = ZY_D_RBRACE;
        message = "expected }";
    } else {
        spec.kind = ZY_AST_LIST;
        close = ZY_D_RBRACKET;
        message = "expected ]";
    }
    NodeList items = {0};
    Node *result = NULL;
    while (peek(p).code != close) {
        Node *item = zy_parser_expression(p, 0, depth + 1);
        if (!item) goto done;
        if (!items.count) {
            if (spec.kind == ZY_AST_TUPLE && peek(p).code != ZY_D_COMMA)
                return close_delimiter(p, open, close, message) ? item : NULL;
            if (spec.kind == ZY_AST_MAP && peek(p).code != ZY_D_COLON)
                spec.kind = ZY_AST_SET;
        }
        if (!zy_parser_append(p, &items, item)) goto done;
        if (spec.kind == ZY_AST_MAP) {
            if (!zy_parser_expect(p, ZY_D_COLON, "expected : after map key") ||
                !zy_parser_append(p, &items, zy_parser_expression(p, 0, depth + 1))) goto done;
        } else if (spec.kind == ZY_AST_SET && peek(p).code == ZY_D_COLON) {
            zy_parser_fail(p, "cannot mix set elements and map entries");
            goto done;
        }
        if (peek(p).code != ZY_D_COMMA) break;
        zy_parser_advance(p);
    }
    if (close_delimiter(p, open, close, message)) {
        spec.span.end = p->end;
        spec.as.children = list_view(items);
        result = zy_parser_make(p, spec);
    }
done:
    free(items.items);
    return result;
}

static Node *subscript(Parser *p, ZySourceSpan start, Node *left, unsigned depth)
{
    ZyToken open = zy_parser_advance(p);
    ZyAstSpec spec = {.span = start};
    Node *first = NULL;
    if (peek(p).code != ZY_D_COLON) {
        first = zy_parser_expression(p, 0, depth + 1);
        if (!first) return NULL;
    }
    if (peek(p).code != ZY_D_COLON) {
        spec.kind = ZY_AST_INDEX;
        spec.as.index.object = left;
        spec.as.index.index = first;
    } else {
        spec.kind = ZY_AST_SLICE;
        spec.as.slice.object = left;
        spec.as.slice.start = first;
        zy_parser_advance(p);
        if (peek(p).code != ZY_D_RBRACKET && peek(p).code != ZY_D_COLON) {
            spec.as.slice.stop = zy_parser_expression(p, 0, depth + 1);
            if (!spec.as.slice.stop) return NULL;
        }
        if (peek(p).code == ZY_D_COLON) {
            zy_parser_advance(p);
            if (peek(p).code != ZY_D_RBRACKET) {
                spec.as.slice.step = zy_parser_expression(p, 0, depth + 1);
                if (!spec.as.slice.step) return NULL;
            }
        }
    }
    if (!close_delimiter(p, open, ZY_D_RBRACKET, "expected ]")) return NULL;
    spec.span.end = p->end;
    return zy_parser_make(p, spec);
}

static Node *prefix(Parser *p, int min_bp, unsigned depth)
{
    ZyToken t = peek(p);
    ZyAstSpec spec = {.span = t.span};
    if (t.kind == ZY_T_NAME || t.code == ZY_KW_THIS) spec.kind = ZY_AST_NAME;
    else if (t.kind == ZY_T_WHOLE || t.kind == ZY_T_REAL || t.kind == ZY_T_TEXT ||
             t.kind == ZY_T_RUNE || t.code == ZY_KW_NIL || t.code == ZY_KW_TRUE ||
             t.code == ZY_KW_FALSE) spec.kind = ZY_AST_LITERAL;
    else if (t.code == ZY_D_LBRACKET || t.code == ZY_D_LBRACE || t.code == ZY_D_LPAREN) {
        return collection(p, depth);
    } else if (t.code == ZY_OP_PLUS || t.code == ZY_OP_MINUS || t.code == ZY_OP_BIT_NOT ||
               t.code == ZY_KW_AWAIT || (t.code == ZY_KW_NOT && min_bp <= BP_NOT)) {
        zy_parser_advance(p);
        spec.kind = ZY_AST_UNARY;
        spec.as.unary.op = t.span;
        spec.as.unary.operand = zy_parser_expression(p, t.code == ZY_KW_NOT ? BP_NOT : BP_PREFIX, depth + 1);
        if (!spec.as.unary.operand) return NULL;
        spec.span.end = p->end;
        return zy_parser_make(p, spec);
    } else return zy_parser_fail(p, "expected operand");
    zy_parser_advance(p);
    return zy_parser_make(p, spec);
}

static Node *call(Parser *p, ZyAstSpec spec, unsigned depth)
{
    ZyToken open = zy_parser_advance(p);
    NodeList args = {0};
    Node *node = NULL;
    if (peek(p).code != ZY_D_RPAREN) {
        for (;;) {
            if (!zy_parser_append(p, &args, zy_parser_expression(p, 0, depth + 1))) goto done;
            if (peek(p).code != ZY_D_COMMA) break;
            zy_parser_advance(p);
        }
    }
    if (close_delimiter(p, open, ZY_D_RPAREN, "expected )")) {
        spec.span.end = p->end;
        spec.as.call.args = list_view(args);
        node = zy_parser_make(p, spec);
    }
done:
    free(args.items);
    return node;
}

Node *zy_parser_expression(Parser *p, int min_bp, unsigned depth)
{
    if (depth >= 64) return zy_parser_fail(p, "expression nesting limit");
    ZySourceSpan start = peek(p).span;
    Node *left = prefix(p, min_bp, depth);
    bool compared = false;
    while (left) {
        ZyToken op = peek(p);
        ZyAstSpec spec = {.span = start};
        if (op.code == ZY_D_LPAREN) {
            spec.kind = ZY_AST_CALL;
            spec.as.call.callee = left;
            left = call(p, spec, depth);
            continue;
        }
        if (op.code == ZY_D_LBRACKET) {
            left = subscript(p, start, left, depth);
            continue;
        } else if (op.code == ZY_OP_DOT) {
            zy_parser_advance(p);
            if (peek(p).kind != ZY_T_NAME) return zy_parser_fail(p, "expected member name");
            spec.kind = ZY_AST_MEMBER;
            spec.as.member.object = left;
            spec.as.member.name = zy_parser_advance(p).span;
        } else {
            bool pair = op.code == ZY_KW_NOT && zy_tokens_peek(p->stream, 1).code == ZY_KW_WITHIN;
            int bp = pair ? BP_COMPARE : binding_power(op.code);
            if (!bp || bp < min_bp) break;
            if (bp == BP_COMPARE && compared) return zy_parser_fail(p, "chained comparison");
            compared = bp == BP_COMPARE;
            zy_parser_advance(p);
            if (pair) op.span.end = zy_parser_advance(p).span.end;
            spec.kind = ZY_AST_BINARY;
            spec.as.binary.code = pair ? ZY_AST_OP_NOT_WITHIN : ZY_AST_OP_TOKEN;
            spec.as.binary.op = op.span;
            spec.as.binary.left = left;
            int right_bp = bp == BP_POWER || bp == BP_COALESCE ? bp : bp + 1;
            spec.as.binary.right = zy_parser_expression(p, right_bp, depth + 1);
            if (!spec.as.binary.right) return NULL;
        }
        spec.span.end = p->end;
        left = zy_parser_make(p, spec);
    }
    return left;
}

ZyParseResult zy_parse_expression(ZySource source, ZyAstArena *arena)
{
    Parser p = {.arena = arena};
    if (!parser_open(&p, source)) return p.result;
    Node *root = zy_parser_expression(&p, 0, 0);
    if (root && peek(&p).kind == ZY_T_NEWLINE) zy_parser_advance(&p);
    if (root && peek(&p).kind != ZY_T_EOF) zy_parser_fail(&p, "unexpected token");
    else p.result.root = root;
    zy_tokens_close(p.stream);
    return p.result;
}
