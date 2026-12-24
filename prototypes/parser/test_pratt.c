#include "pratt.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#ifdef NDEBUG
#error "Pratt tests require active assertions"
#endif

#define A(text) {ZY_ATOM, text}
#define OP(text) {ZY_OPERATOR, text}
#define LP {ZY_OPEN, "("}
#define RP {ZY_CLOSE, ")"}
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

/* Compare every node, its arity and both child positions with a prefix tree. */
static const char *zy_expect_text(const char *expected, const char *text)
{
    size_t len = strlen(text);
    assert(strncmp(expected, text, len) == 0);
    return expected + len;
}

static const char *zy_expect_tree(const ZyExprNode *node, const char *expected)
{
    assert(node);
    if (!node->right) {
        assert(!node->left);
        return zy_expect_text(expected, node->text);
    }
    expected = zy_expect_text(expected, "(");
    expected = zy_expect_text(expected, node->text);
    if (node->left) {
        expected = zy_expect_tree(node->left, zy_expect_text(expected, " "));
    }
    expected = zy_expect_tree(node->right, zy_expect_text(expected, " "));
    return zy_expect_text(expected, ")");
}

typedef struct {
    const char *tree;
    size_t count;
    ZyExprToken tokens[12];
} TreeCase;

static void zy_test_trees(void)
{
    const TreeCase cases[] = {
        {"(+ 2 (* 3 4))", 5, {A("2"), OP("+"), A("3"), OP("*"), A("4")}},
        {"(* (+ 2 3) 4)", 7, {LP, A("2"), OP("+"), A("3"), RP, OP("*"), A("4")}},
        {"(** 2 (** 3 2))", 5, {A("2"), OP("**"), A("3"), OP("**"), A("2")}},
        {"(- (- 10 5) 2)", 5, {A("10"), OP("-"), A("5"), OP("-"), A("2")}},
        {"(not true)", 2, {OP("not"), A("true")}},
        {"(and (> x 0) (< x 10))", 7,
         {A("x"), OP(">"), A("0"), OP("and"), A("x"), OP("<"), A("10")}},
        {"(?? x 10)", 3, {A("x"), OP("??"), A("10")}},
        {"(- (** 2 2))", 4, {OP("-"), A("2"), OP("**"), A("2")}},
        {"(** 2 (- 2))", 4, {A("2"), OP("**"), OP("-"), A("2")}},
        {"(?? (or a (and b (not (== c d)))) (?? e f))", 12,
         {A("a"), OP("or"), A("b"), OP("and"), OP("not"), A("c"), OP("=="),
          A("d"), OP("??"), A("e"), OP("??"), A("f")}},
        {"(% (// (/ a b) c) (+ (~ d)))", 9,
         {A("a"), OP("/"), A("b"), OP("//"), A("c"), OP("%"), OP("+"), OP("~"), A("d")}},
        {"(<= (>= a b) (!= c d))", 11,
         {LP, A("a"), OP(">="), A("b"), RP, OP("<="), LP, A("c"), OP("!="), A("d"), RP}}
    };
    for (size_t i = 0; i < COUNT(cases); i++) {
        ZyExprNode nodes[12];
        ZyExprResult r = zy_parse_expression(cases[i].tokens, cases[i].count, nodes, COUNT(nodes));
        assert(r.status == ZY_PARSE_OK);
        assert(*zy_expect_tree(r.root, cases[i].tree) == '\0');
    }
}

static void zy_test_errors(void)
{
    const struct {
        ZyExprStatus status;
        size_t index, count;
        ZyExprToken tokens[5];
    } cases[] = {
        {ZY_EXPECT_OPERAND, 0, 0, {A("")}},
        {ZY_EXPECT_OPERAND, 2, 2, {A("x"), OP("+")}},
        {ZY_EXPECT_OPERAND, 1, 2, {LP, RP}},
        {ZY_EXPECT_OPERAND, 0, 2, {OP("*"), A("x")}},
        {ZY_EXPECT_OPERAND, 2, 4, {A("x"), OP("+"), OP("not"), A("y")}},
        {ZY_EXPECT_CLOSE, 2, 2, {LP, A("x")}},
        {ZY_UNEXPECTED_TOKEN, 1, 2, {A("x"), RP}},
        {ZY_UNEXPECTED_TOKEN, 1, 2, {A("x"), A("y")}},
        {ZY_CHAIN_UNSPECIFIED, 3, 5, {A("a"), OP("<"), A("b"), OP("<"), A("c")}}
    };
    ZyExprNode nodes[6];
    for (size_t i = 0; i < COUNT(cases); i++) {
        ZyExprResult r = zy_parse_expression(cases[i].tokens, cases[i].count, nodes, COUNT(nodes));
        assert(!r.root && r.status == cases[i].status && r.index == cases[i].index);
    }
    const ZyExprToken sum[] = {A("1"), OP("+"), A("2")};
    ZyExprResult full = zy_parse_expression(sum, COUNT(sum), nodes, 2);
    assert(!full.root && full.status == ZY_TREE_FULL && full.index == 1);
    ZyExprToken deep[100];
    for (size_t i = 0; i < COUNT(deep); i++) {
        deep[i] = (ZyExprToken)LP;
    }
    ZyExprResult limit = zy_parse_expression(deep, COUNT(deep), nodes, COUNT(nodes));
    assert(!limit.root && limit.status == ZY_DEPTH_LIMIT && limit.index < COUNT(deep));
}

int main(void)
{
    zy_test_trees();
    zy_test_errors();
    puts("OK: expression trees, associativity, precedence, diagnostics and limits");
    return 0;
}
