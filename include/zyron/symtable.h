#ifndef ZYRON_SYMTABLE_H
#define ZYRON_SYMTABLE_H

#include "zyron/type.h"

#include <stdbool.h>
#include <stddef.h>

/* Returned instead of a slot when a sealed name would be rebound. */
#define ZY_SCOPE_SEALED (-2)
#define ZY_SCOPE_NO_MEMORY (-3)

typedef struct {
    char *name;
    int slot;
    bool sealed;
    bool captured; /* used by a nested function, needs a cell */
    bool annotated;
    ZyType type; /* of every value stored here, DYNAMIC without an annotation */
    ZyType element_type; /* T of vector[T], DYNAMIC for an unparameterized type */
} ZySymbol;

/* Where a new closure takes a cell from when the function is created. */
typedef struct {
    int index;
    bool from_local; /* true: local slot of the parent, false: its capture */
} ZyCapture;

typedef struct ZyScope {
    struct ZyScope *parent; /* enclosing function, NULL for global */
    ZySymbol *symbols;
    size_t count;
    size_t capacity;
    ZyCapture *captures;
    size_t capture_count;
    size_t capture_capacity;
} ZyScope;

/* The next capacity of a full array: first, then twice as much. Returns 0 when
 * item_size is 0, the size in bytes would overflow size_t or an index would
 * not fit in int. */
size_t zy_next_capacity(size_t capacity, size_t first, size_t item_size);
/* The parent is not owned: it must outlive the new scope. */
ZyScope *zy_scope_new(ZyScope *parent);
/* Plain assignment: returns the slot, ZY_SCOPE_SEALED, or -1 when out of memory. */
int zy_scope_declare(ZyScope *scope, const char *name);
/* `seal name = ...`: same results; the name must be new in this scope. */
int zy_scope_declare_sealed(ZyScope *scope, const char *name);
int zy_scope_find(const ZyScope *scope, const char *name);
/* `name: type`. False when the slot already has another annotation. */
bool zy_scope_annotate(ZyScope *scope, int slot, ZyType type);
/* Searches outwards. Sets *owner to the scope that holds the name, or NULL.
 * Marks the symbol captured when it is a local of an enclosing function.
 * Declare all names of a function before resolving its uses. */
int zy_scope_resolve(ZyScope *scope, const char *name, ZyScope **owner);
/* For a name that is not local to scope: returns its index in scope->captures,
 * adding it here and in every function in between. Returns -1 when the name is
 * global or unknown, ZY_SCOPE_NO_MEMORY when out of memory. */
int zy_scope_capture(ZyScope *scope, const char *name);
void zy_scope_free(ZyScope *scope);

#endif
