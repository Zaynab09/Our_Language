#ifndef ZYRON_SEMANTIC_H
#define ZYRON_SEMANTIC_H

#include "ast.h" /* Umed's module, see feature/classes */
#include "zyron/symtable.h"

/* Deeper trees are refused so that recursion cannot exhaust the C stack. */
#define ZY_SEMANTIC_MAX_DEPTH 1000

typedef enum {
    ZY_SEMANTIC_OK,
    ZY_SEMANTIC_NO_MEMORY,
    ZY_SEMANTIC_BAD_INPUT, /* not a MODULE or it does not match the source */
    ZY_SEMANTIC_TOO_DEEP,
    ZY_SEMANTIC_UNKNOWN_NAME,
    ZY_SEMANTIC_DUPLICATE_PARAM,
    ZY_SEMANTIC_GIVE_OUTSIDE_FUNC,
    ZY_SEMANTIC_EMIT_OUTSIDE_FUNC,
    ZY_SEMANTIC_GIVE_IN_STREAM,
    ZY_SEMANTIC_STOP_OUTSIDE_CYCLE,
    ZY_SEMANTIC_SKIP_OUTSIDE_CYCLE,
    ZY_SEMANTIC_SEALED_REASSIGNED, /* x = 2 after seal x */
    ZY_SEMANTIC_SEAL_DECLARED,     /* seal x when x already exists here */
    ZY_SEMANTIC_BLUEPRINT_BODY,    /* only methods, name = value and null */
    ZY_SEMANTIC_METHOD_THIS,       /* the first parameter must be this */
    ZY_SEMANTIC_LEAVES_ENSURE,     /* give, stop or skip would leave an ensure block */
    ZY_SEMANTIC_UNKNOWN_TYPE,      /* x: wholee */
    ZY_SEMANTIC_TYPE_CONFLICT,     /* x: text after x: whole in the same scope */
    ZY_SEMANTIC_TYPE_MISMATCH,     /* see expected and found */
    ZY_SEMANTIC_OCTET_RANGE,       /* a literal outside 0..255 */
    ZY_SEMANTIC_TYPE_ARGUMENT      /* only vector accepts a concrete element type */
} ZySemanticStatus;

typedef struct {
    const ZyAstNode *node; /* MODULE or FUNC */
    ZyScope *scope;        /* slots 0..arity-1 are the parameters */
    size_t arity;
    bool is_stream; /* contains emit */
    ZySourceSpan give;    /* first give, empty when there is none */
} ZySemanticFunction;

typedef struct {
    const char *source;
    char *name; /* scratch buffer for one name */
    ZySemanticFunction *functions; /* [0] is the module, then source order */
    size_t count;
    size_t capacity;
    ZySourceSpan error; /* place of the first error */
    ZyType expected, found; /* only for TYPE_MISMATCH */
} ZySemantic;

typedef enum {
    ZY_NAME_LOCAL,   /* index: slot; symbols[slot].captured means a cell */
    ZY_NAME_CAPTURE, /* index: position in scope->captures */
    ZY_NAME_GLOBAL,  /* index: slot in the module scope */
    ZY_NAME_BUILTIN, /* index: row of builtins.def */
    ZY_NAME_UNKNOWN,
    ZY_NAME_NO_MEMORY
} ZyNameKind;

typedef struct {
    ZyNameKind kind;
    int index;
} ZyNameRef;

/* An annotation covers every binding of the name in its scope, also the earlier
 * ones. Only certain mismatches are errors here. The compiler checks each other
 * store into a slot whose symbols[slot].type is not DYNAMIC at run time, and
 * the parameters on entry.
 *
 * Stops at the first error. An empty source may be NULL. The source and the AST arena must outlive the
 * result. Call zy_semantic_free afterwards, also when this fails. */
ZySemanticStatus zy_semantic_analyze(ZySemantic *result,
                                     const ZyAstNode *module,
                                     const char *source, size_t length);

/* For the compiler: where a name used or assigned in this scope lives. */
ZyNameRef zy_semantic_resolve(ZySemantic *semantic, ZyScope *scope, ZySourceSpan name);

/* Resolve a validated annotation, including fields that have no local slot. */
ZySemanticStatus zy_semantic_annotation(ZySemantic *semantic, ZySourceSpan name,
                                        ZySourceSpan element, ZyType *type, ZyType *item);

/* Element type of a known vector binding, DYNAMIC for other receivers. */
ZyType zy_semantic_element_type(ZySemantic *semantic, const ZyScope *scope,
                                const ZyAstNode *receiver);

/* The entry of a FUNC or MODULE node, or NULL. */
const ZySemanticFunction *zy_semantic_function(const ZySemantic *semantic,
                                               const ZyAstNode *node);
void zy_semantic_free(ZySemantic *semantic);

#endif
