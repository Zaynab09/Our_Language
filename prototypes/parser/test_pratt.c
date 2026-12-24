#include "test_parser.h"

static const char *match(const char *tree, const char *text, size_t length)
{
    assert(strncmp(tree, text, length) == 0);
    return tree + length;
}

/* Match nested prefix notation against the immutable AST and source slices. */
static const char *tree_shape(const ZyAstNode *node, ZySource src, const char *tree)
{
    const ZyAstSpec *spec = zy_ast_view(node);
    assert(spec && spec->span.file_id == src.file_id && spec->span.end <= src.length);
    if (spec->kind == ZY_AST_NAME || spec->kind == ZY_AST_LITERAL)
        return match(tree, src.bytes + spec->span.begin, spec->span.end - spec->span.begin);
    bool binary = spec->kind == ZY_AST_BINARY;
    assert(binary || spec->kind == ZY_AST_UNARY);
    ZySourceSpan op = binary ? spec->as.binary.op : spec->as.unary.op;
    tree = match(tree, "(", 1);
    tree = match(tree, src.bytes + op.begin, op.end - op.begin);
    if (binary) tree = tree_shape(spec->as.binary.left, src, match(tree, " ", 1));
    tree = tree_shape(binary ? spec->as.binary.right : spec->as.unary.operand,
                      src, match(tree, " ", 1));
    return match(tree, ")", 1);
}

void test_pratt(void)
{
    const struct { const char *text, *tree; } cases[] = {
        {"2+3*4", "(+ 2 (* 3 4))"}, {"(2+3)*4", "(* (+ 2 3) 4)"},
        {"2**3**2", "(** 2 (** 3 2))"}, {"10-5-2", "(- (- 10 5) 2)"},
        {"not true", "(not true)"}, {"x>0 and x<10", "(and (> x 0) (< x 10))"},
        {"x??10", "(?? x 10)"}, {"-2**2", "(- (** 2 2))"}, {"2**-2", "(** 2 (- 2))"},
        {"a or b and not c==d ?? e ?? f", "(?? (or a (and b (not (== c d)))) (?? e f))"},
        {"a/b//c % +~d", "(% (// (/ a b) c) (+ (~ d)))"},
        {"(a>=b)<=(c!=d)", "(<= (>= a b) (!= c d))"},
        {"a not  within b|c^d&e shl f+g", "(not  within a (| b (^ c (& d (shl e (+ f g))))))"}
    };
    ZyAstArena arena = {.limit = 512};
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        ZySource src = source(cases[i].text);
        ZyParseResult r = zy_parse_expression(src, &arena);
        assert(!r.error && *tree_shape(r.root, src, cases[i].tree) == '\0');
        if (strstr(src.bytes, "within"))
            assert(zy_ast_view(r.root)->as.binary.code == ZY_AST_OP_NOT_WITHIN);
        test_reset(&arena);
    }
    char deep[140];
    memset(deep, '(', 65);
    deep[65] = '1';
    memset(deep + 66, ')', 65);
    deep[131] = '\0';
    ZyParseResult r = zy_parse_expression(source(deep), &arena);
    assert(!r.root && strcmp(r.error, "expression nesting limit") == 0);
    test_reset(&arena);
}
