#include "descent.h"
#include <string.h>

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
typedef struct {
    const ZyExprToken *tokens;
    size_t count, pos, statements, expressions;
    ZyProgramStorage *store;
    ZyProgramResult result;
} Reader;

static int at(Reader *r, ZyExprTokenKind kind)
{
    return r->pos < r->count && r->tokens[r->pos].kind == kind;
}

static int word(Reader *r, const char *text)
{
    return at(r, ZY_KEYWORD) && strcmp(r->tokens[r->pos].text, text) == 0;
}

static ZyStmt *fail(Reader *r, const char *error)
{
    r->result.error = error;
    r->result.index = r->pos;
    return NULL;
}

static int take(Reader *r, ZyExprTokenKind kind, const char *error)
{
    if (!at(r, kind)) {
        fail(r, error);
        return 0;
    }
    r->pos++;
    return 1;
}

static ZyStmt *node(Reader *r, ZyStmtKind kind)
{
    if (r->statements == COUNT(r->store->statements))
        return fail(r, "statement capacity exceeded");
    ZyStmt *s = &r->store->statements[r->statements++];
    *s = (ZyStmt){.kind = kind};
    return s;
}

static int expression(Reader *r, ZyStmt *s, ZyExprTokenKind end)
{
    size_t start = r->pos;
    while (r->pos < r->count && !at(r, end) && !at(r, ZY_NEWLINE) &&
           !at(r, ZY_INDENT) && !at(r, ZY_DEDENT) && !at(r, ZY_EOF))
        r->pos++;
    ZyExprResult e = zy_parse_expression(r->tokens + start, r->pos - start,
        r->store->expressions + r->expressions, COUNT(r->store->expressions) - r->expressions);
    if (!e.root) {
        fail(r, "invalid expression");
        r->result.index = start + e.index;
        r->result.expression_status = e.status;
        return 0;
    }
    s->expr = e.root;
    r->expressions += e.nodes_used;
    return 1;
}

static ZyStmt *statement(Reader *r, unsigned depth);

static int sequence(Reader *r, ZyStmt *parent, ZyExprTokenKind end, unsigned depth)
{
    ZyStmt **tail = &parent->first;
    while (!at(r, end)) {
        if (r->pos == r->count || at(r, ZY_EOF))
            return take(r, end, end == ZY_DEDENT ? "expected DEDENT" : "expected EOF");
        *tail = statement(r, depth);
        if (!*tail) return 0;
        tail = &(*tail)->next;
    }
    r->pos++;
    return 1;
}

static ZyStmt *block(Reader *r, unsigned depth)
{
    if (depth >= 48) return fail(r, "block nesting limit");
    if (!take(r, ZY_COLON, "expected colon") || !take(r, ZY_NEWLINE, "expected NEWLINE") ||
        !take(r, ZY_INDENT, "expected INDENT")) return NULL;
    if (at(r, ZY_DEDENT)) return fail(r, "empty block");
    ZyStmt *b = node(r, ZY_BLOCK);
    return b && sequence(r, b, ZY_DEDENT, depth + 1) ? b : NULL;
}

static int parameters(Reader *r, ZyStmt *s)
{
    if (!take(r, ZY_OPEN, "expected (")) return 0;
    if (!at(r, ZY_CLOSE)) {
        s->parameters = r->tokens + r->pos;
        do {
            if (!take(r, ZY_NAME, "expected parameter name")) return 0;
            s->parameter_count++;
            if (!at(r, ZY_COMMA)) break;
            r->pos++;
        } while (1);
    }
    return take(r, ZY_CLOSE, "expected )");
}

static ZyStmt *conditional(Reader *r, ZyStmt *s, unsigned depth)
{
    ZyStmt *arm = s;
    for (;;) {
        if (arm->kind != ZY_ELSE && !expression(r, arm, ZY_COLON)) return NULL;
        arm->body = block(r, depth);
        if (!arm->body) return NULL;
        if (arm->kind == ZY_ELSE || (!word(r, "maybe") && !word(r, "else"))) return s;
        arm->branch = node(r, word(r, "maybe") ? ZY_MAYBE : ZY_ELSE);
        if (!arm->branch) return NULL;
        arm = arm->branch;
        r->pos++;
    }
}

static ZyStmt *statement(Reader *r, unsigned depth)
{
    static const struct { const char *word; ZyStmtKind kind; } keywords[] = {
        {"func", ZY_FUNC}, {"give", ZY_GIVE}, {"when", ZY_WHEN}, {"cycle", ZY_CYCLE},
        {"until", ZY_UNTIL}, {"stop", ZY_STOP}, {"skip", ZY_SKIP}, {"emit", ZY_EMIT},
        {"null", ZY_NULL}
    };
    ZyStmtKind kind = ZY_EXPR_STMT;
    if (at(r, ZY_KEYWORD)) {
        for (size_t i = 0; i < COUNT(keywords); i++) {
            if (word(r, keywords[i].word)) {
                kind = keywords[i].kind;
                break;
            }
        }
        if (kind == ZY_EXPR_STMT) return fail(r, "unexpected keyword");
        r->pos++;
    } else if (at(r, ZY_NAME) && r->count - r->pos > 1 &&
               r->tokens[r->pos + 1].kind == ZY_ASSIGN) {
        kind = ZY_BIND;
    }
    ZyStmt *s = node(r, kind);
    if (!s) return NULL;
    if (kind == ZY_FUNC || kind == ZY_CYCLE || kind == ZY_BIND) {
        if (!take(r, ZY_NAME, "expected name")) return NULL;
        s->name = r->tokens[r->pos - 1].text;
    }
    if (kind == ZY_FUNC) {
        if (!parameters(r, s)) return NULL;
    } else if (kind == ZY_CYCLE) {
        if (!word(r, "within")) return fail(r, "expected within");
        r->pos++;
    } else if (kind == ZY_BIND) {
        r->pos++; /* Confirmed '=' in lookahead. */
    }
    if (kind == ZY_WHEN) return conditional(r, s, depth);
    if (kind == ZY_CYCLE || kind == ZY_UNTIL || kind == ZY_FUNC) {
        if (kind != ZY_FUNC && !expression(r, s, ZY_COLON)) return NULL;
        s->body = block(r, depth);
        return s->body ? s : NULL;
    }
    if (kind != ZY_STOP && kind != ZY_SKIP && kind != ZY_NULL &&
        !expression(r, s, ZY_NEWLINE)) return NULL;
    return take(r, ZY_NEWLINE, "expected NEWLINE") ? s : NULL;
}

ZyProgramResult zy_parse_program(const ZyExprToken *tokens, size_t count,
                                 ZyProgramStorage *storage)
{
    Reader r = {.tokens = tokens, .count = count, .store = storage};
    if (!storage || (!tokens && count)) {
        fail(&r, "invalid input");
        return r.result;
    }
    ZyStmt *root = node(&r, ZY_PROGRAM);
    if (sequence(&r, root, ZY_EOF, 0)) {
        if (r.pos == count) r.result.root = root;
        else fail(&r, "tokens after EOF");
    }
    return r.result;
}
