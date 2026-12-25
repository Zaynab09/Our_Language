#ifndef ZY_PARSER_INTERNAL_H
#define ZY_PARSER_INTERNAL_H
#include "pratt.h"
#include <stdlib.h>

typedef const ZyAstNode Node;
typedef struct {
    ZyTokenStream *stream;
    ZyAstArena *arena;
    const char *source;
    ZyParseResult result;
    size_t end; /* Last consumed non-layout token, including closing delimiters. */
} Parser;

typedef struct {
    Node **items;
    size_t count, capacity;
} NodeList;

static inline ZyToken peek(Parser *p) { return zy_tokens_peek(p->stream, 0); }
static inline ZyAstList list_view(NodeList list) {
    return (ZyAstList){list.items, list.count};
}

bool parser_open(Parser *p, ZySource source);
ZyToken zy_parser_advance(Parser *p);
Node *zy_parser_fail(Parser *p, const char *message);
Node *zy_parser_make(Parser *p, ZyAstSpec spec);
bool zy_parser_append(Parser *p, NodeList *list, Node *node);
bool zy_parser_expect(Parser *p, ZyTokenCode code, const char *message);
Node *zy_parser_expression(Parser *p, int min_bp, unsigned depth);
#endif
