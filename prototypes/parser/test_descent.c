#include "descent.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#ifdef NDEBUG
#error "Tests require assertions"
#endif
#define N(x) {ZY_NAME,x}
#define A(x) {ZY_ATOM,x}
#define K(x) {ZY_KEYWORD,x}
#define O(x) {ZY_OPERATOR,x}
#define NL {ZY_NEWLINE,"NEWLINE"}
#define IN {ZY_INDENT,"INDENT"}
#define OUT {ZY_DEDENT,"DEDENT"}
#define END {ZY_EOF,"EOF"}
#define COL {ZY_COLON,":"}
#define EQ {ZY_ASSIGN,"="}
#define LP {ZY_OPEN,"("}
#define RP {ZY_CLOSE,")"}
#define COM {ZY_COMMA,","}
#define COUNT(a) (sizeof(a)/sizeof((a)[0]))
#define IS(a,b) (strcmp((a),(b)) == 0)

static void test_program(void)
{
    const ZyExprToken tokens[] = {
        N("x"), EQ, A("2"), O("+"), A("3"), O("*"), A("4"), NL,
        K("func"), N("numbers"), LP, N("items"), COM, N("limit"), RP, COL, NL, IN,
            K("cycle"), N("i"), K("within"), N("items"), COL, NL, IN,
                K("when"), N("i"), O(">"), N("limit"), COL, NL, IN,
                    K("stop"), NL, OUT,
                K("maybe"), N("i"), O("=="), A("0"), COL, NL, IN,
                    K("skip"), NL, OUT,
                K("else"), COL, NL, IN, K("emit"), N("i"), NL, OUT,
            OUT,
            K("until"), N("x"), COL, NL, IN, K("null"), NL, OUT,
            K("give"), N("limit"), NL,
        OUT,
        N("show"), LP, N("x"), COM, N("numbers"), LP, RP, RP, NL, END
    };
    ZyProgramStorage storage;
    ZyProgramResult result = zy_parse_program(tokens, COUNT(tokens), &storage);
    assert(!result.error && result.root && result.root->kind == ZY_PROGRAM);
    const ZyStmt *x = result.root->first;
    assert(x->kind == ZY_BIND && IS(x->name,"x") && IS(x->expr->text,"+"));
    assert(IS(x->expr->left->text,"2") && IS(x->expr->right->text,"*"));
    assert(IS(x->expr->right->left->text,"3") && IS(x->expr->right->right->text,"4"));
    const ZyStmt *fn = x->next;
    assert(fn->kind == ZY_FUNC && IS(fn->name,"numbers") && fn->parameter_count == 2);
    assert(IS(fn->parameters[0].text,"items") && IS(fn->parameters[2].text,"limit"));
    assert(fn->body->kind == ZY_BLOCK);
    const ZyStmt *cycle = fn->body->first;
    assert(cycle->kind == ZY_CYCLE && IS(cycle->name,"i") && IS(cycle->expr->text,"items"));
    const ZyStmt *when = cycle->body->first;
    assert(!when->next && when->kind == ZY_WHEN && IS(when->expr->text,">"));
    assert(when->body->first->kind == ZY_STOP);
    const ZyStmt *maybe = when->branch;
    assert(maybe->kind == ZY_MAYBE && IS(maybe->expr->text,"=="));
    assert(maybe->body->first->kind == ZY_SKIP);
    const ZyStmt *otherwise = maybe->branch;
    assert(otherwise->kind == ZY_ELSE && !otherwise->branch && !otherwise->expr);
    assert(otherwise->body->first->kind == ZY_EMIT && IS(otherwise->body->first->expr->text,"i"));
    const ZyStmt *until = cycle->next;
    assert(until->kind == ZY_UNTIL && IS(until->expr->text,"x") && until->body->first->kind == ZY_NULL);
    assert(until->next->kind == ZY_GIVE && IS(until->next->expr->text,"limit") && !until->next->next);
    assert(fn->next->kind == ZY_EXPR_STMT && !fn->next->next);
    const ZyExprNode *call = fn->next->expr;
    assert(IS(call->text,"(") && IS(call->left->text,"show"));
    assert(IS(call->right->left->text,"x") && IS(call->right->right->left->left->text,"numbers"));
    assert(!call->right->right->left->right && !call->right->right->right);
}

static void test_errors(void)
{
    const struct {
        const char *error;
        size_t index, count;
        ZyExprToken tokens[12];
    } cases[] = {
        {"expected EOF", 0, 0, {END}},
        {"tokens after EOF", 1, 2, {END,END}},
        {"expected NEWLINE", 1, 2, {K("null"),END}},
        {"expected INDENT", 4, 5, {K("when"),A("true"),COL,NL,END}},
        {"expected colon", 2, 3, {K("until"),N("x"),NL}},
        {"empty block", 5, 7, {K("until"),N("x"),COL,NL,IN,OUT,END}},
        {"expected DEDENT", 7, 8, {K("until"),N("x"),COL,NL,IN,K("skip"),NL,END}},
        {"unexpected keyword", 0, 2, {K("else"),COL}},
        {"expected within", 2, 3, {K("cycle"),N("i"),COL}},
        {"expected parameter name", 5, 6, {K("func"),N("f"),LP,N("a"),COM,RP}},
        {"invalid expression", 4, 6, {N("x"),EQ,A("1"),O("+"),NL,END}},
        {"invalid expression", 1, 3, {K("emit"),NL,END}},
        {"invalid expression", 0, 2, {OUT,END}},
        {"invalid expression", 0, 2, {IN,END}},
        {"invalid expression", 3, 5, {N("f"),LP,A("1"),NL,END}}
    };
    ZyProgramStorage storage;
    for (size_t i = 0; i < COUNT(cases); i++) {
        ZyProgramResult r = zy_parse_program(cases[i].tokens, cases[i].count, &storage);
        assert(!r.root && r.error && IS(r.error,cases[i].error) && r.index == cases[i].index);
    }
    const ZyExprToken empty[] = {END};
    ZyProgramResult r = zy_parse_program(empty, COUNT(empty), &storage);
    assert(r.root && !r.root->first && !r.error);
}

int main(void)
{
    test_program();
    test_errors();
    puts("OK: program, nested statements, expression trees, layout and errors");
    return 0;
}
