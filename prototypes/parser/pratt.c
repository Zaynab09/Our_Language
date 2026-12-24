#include "pratt.h"
#include <string.h>

enum {
    BP_COALESCE = 1, BP_OR, BP_AND, BP_NOT, BP_COMPARE,
    BP_ADD, BP_MULTIPLY, BP_PREFIX, BP_POWER
};
enum { MAX_DEPTH = 64 };

typedef struct {
    const char *text;
    int left_bp, right_bp;
} InfixRule;

/* Equal powers let the same operator bind inside its right operand. */
static const InfixRule rules[] = {
    {"??", BP_COALESCE, BP_COALESCE},
    {"or", BP_OR, BP_OR + 1}, {"and", BP_AND, BP_AND + 1},
    {"==", BP_COMPARE, BP_COMPARE + 1}, {"!=", BP_COMPARE, BP_COMPARE + 1},
    {"<", BP_COMPARE, BP_COMPARE + 1}, {"<=", BP_COMPARE, BP_COMPARE + 1},
    {">", BP_COMPARE, BP_COMPARE + 1}, {">=", BP_COMPARE, BP_COMPARE + 1},
    {"+", BP_ADD, BP_ADD + 1}, {"-", BP_ADD, BP_ADD + 1},
    {"*", BP_MULTIPLY, BP_MULTIPLY + 1}, {"/", BP_MULTIPLY, BP_MULTIPLY + 1},
    {"//", BP_MULTIPLY, BP_MULTIPLY + 1}, {"%", BP_MULTIPLY, BP_MULTIPLY + 1},
    {"**", BP_POWER, BP_POWER}
};

typedef struct {
    const ZyExprToken *tokens;
    size_t count, pos;
    ZyExprNode *nodes;
    size_t capacity, used;
    ZyExprResult result;
} Parser;

static const InfixRule *zy_infix_rule(const ZyExprToken *token)
{
    if (token->kind == ZY_OPERATOR) {
        for (size_t i = 0; i < sizeof rules / sizeof rules[0]; i++) {
            if (strcmp(token->text, rules[i].text) == 0) {
                return &rules[i];
            }
        }
    }
    return NULL;
}

static const ZyExprNode *zy_error(Parser *p, ZyExprStatus status, size_t index)
{
    p->result.status = status;
    p->result.index = index;
    return NULL;
}

static const ZyExprNode *zy_node(Parser *p, size_t index,
                                 const ZyExprNode *left, const ZyExprNode *right)
{
    if (p->used == p->capacity) {
        return zy_error(p, ZY_TREE_FULL, index);
    }
    ZyExprNode *node = &p->nodes[p->used++];
    *node = (ZyExprNode){p->tokens[index].text, left, right};
    return node;
}

static const ZyExprNode *zy_expression(Parser *p, int min_bp, unsigned depth);

static const ZyExprNode *zy_prefix(Parser *p, int min_bp, unsigned depth)
{
    if (p->pos == p->count) {
        return zy_error(p, ZY_EXPECT_OPERAND, p->pos);
    }
    size_t index = p->pos++;
    const ZyExprToken *token = &p->tokens[index];
    if (token->kind == ZY_ATOM || token->kind == ZY_NAME) {
        return zy_node(p, index, NULL, NULL);
    }
    if (token->kind == ZY_OPEN) {
        const ZyExprNode *inside = zy_expression(p, 0, depth + 1);
        if (!inside) {
            return NULL;
        }
        if (p->pos == p->count || p->tokens[p->pos].kind != ZY_CLOSE) {
            return zy_error(p, ZY_EXPECT_CLOSE, p->pos);
        }
        p->pos++;
        return inside;
    }
    if (token->kind == ZY_OPERATOR) {
        int power = BP_PREFIX;
        if (strcmp(token->text, "not") == 0 && min_bp <= BP_NOT) {
            power = BP_NOT;
        } else if (strcmp(token->text, "+") && strcmp(token->text, "-") &&
                   strcmp(token->text, "~")) {
            return zy_error(p, ZY_EXPECT_OPERAND, index);
        }
        const ZyExprNode *operand = zy_expression(p, power, depth + 1);
        return operand ? zy_node(p, index, NULL, operand) : NULL;
    }
    return zy_error(p, ZY_EXPECT_OPERAND, index);
}

/* A call has callee on the left and a source-ordered list of arguments on
 * the right. Each list link stores its expression on the left. */
static const ZyExprNode *zy_call(Parser *p, const ZyExprNode *callee, unsigned depth)
{
    size_t open = p->pos++;
    ZyExprNode *first = NULL;
    ZyExprNode *last = NULL;
    if (p->pos < p->count && p->tokens[p->pos].kind != ZY_CLOSE) {
        for (;;) {
            size_t start = p->pos;
            const ZyExprNode *arg = zy_expression(p, 0, depth + 1);
            if (!arg) return NULL;
            if (p->used == p->capacity) return zy_error(p, ZY_TREE_FULL, start);
            ZyExprNode *link = &p->nodes[p->used++];
            *link = (ZyExprNode){"argument", arg, NULL};
            if (last) last->right = link;
            else first = link;
            last = link;
            if (p->pos == p->count || p->tokens[p->pos].kind != ZY_COMMA) break;
            p->pos++;
        }
    }
    if (p->pos == p->count || p->tokens[p->pos].kind != ZY_CLOSE)
        return zy_error(p, ZY_EXPECT_CLOSE, p->pos);
    p->pos++;
    return zy_node(p, open, callee, first);
}

static const ZyExprNode *zy_expression(Parser *p, int min_bp, unsigned depth)
{
    if (depth >= MAX_DEPTH) {
        return zy_error(p, ZY_DEPTH_LIMIT, p->pos);
    }
    const ZyExprNode *left = zy_prefix(p, min_bp, depth);
    int had_comparison = 0;
    while (left && p->pos < p->count) {
        if (p->tokens[p->pos].kind == ZY_OPEN) {
            left = zy_call(p, left, depth);
            continue;
        }
        const InfixRule *rule = zy_infix_rule(&p->tokens[p->pos]);
        if (!rule || rule->left_bp < min_bp) {
            break;
        }
        if (rule->left_bp == BP_COMPARE && had_comparison) {
            return zy_error(p, ZY_CHAIN_UNSPECIFIED, p->pos);
        }
        had_comparison = rule->left_bp == BP_COMPARE;
        size_t index = p->pos++;
        const ZyExprNode *right = zy_expression(p, rule->right_bp, depth + 1);
        left = right ? zy_node(p, index, left, right) : NULL;
    }
    return left;
}

ZyExprResult zy_parse_expression(const ZyExprToken *tokens, size_t count,
                                 ZyExprNode *nodes, size_t capacity)
{
    Parser p = {.tokens = tokens, .count = count, .nodes = nodes, .capacity = capacity};
    const ZyExprNode *root = zy_expression(&p, 0, 0);
    if (root && p.pos < count) {
        zy_error(&p, ZY_UNEXPECTED_TOKEN, p.pos);
    } else {
        p.result.root = root;
        p.result.nodes_used = root ? p.used : 0;
    }
    return p.result;
}
