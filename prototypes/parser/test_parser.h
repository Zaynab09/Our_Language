#ifndef ZY_TEST_PARSER_H
#define ZY_TEST_PARSER_H
#include "descent.h"
#include <assert.h>
#include <string.h>

#ifdef NDEBUG
#error "Parser tests require assertions"
#endif
/* Test provider for the allocator hook exposed by ast.h. */
struct ZyAstArena {
    void *allocations[512];
    size_t used, limit;
};
void test_reset(ZyAstArena *arena);
void test_pratt(void);
static inline ZySource source(const char *text)
{
    return (ZySource){text, strlen(text), 37};
}
static inline void check_span(ZySourceSpan span, size_t begin, size_t end)
{
    assert(span.file_id == 37 && span.begin == begin && span.end == end);
}
static inline const ZyAstSpec *view(const ZyAstNode *node, ZyAstKind kind)
{
    const ZyAstSpec *spec = zy_ast_view(node);
    assert(spec && spec->kind == kind);
    return spec;
}
#endif
