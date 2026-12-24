#ifndef ZYRON_SYMTABLE_H
#define ZYRON_SYMTABLE_H

#include <stdbool.h>
#include <stddef.h>

/* Returned instead of a slot when a sealed name would be rebound. */
#define ZY_SCOPE_SEALED (-2)

typedef struct {
    char *name;
    int slot;
    bool sealed;
    bool captured; /* used by a nested function, needs a cell */
} ZySymbol;

typedef struct ZyScope {
    struct ZyScope *parent; /* enclosing function, NULL for global */
    ZySymbol *symbols;
    size_t count;
    size_t capacity;
} ZyScope;

/* The parent is not owned: it must outlive the new scope. */
ZyScope *zy_scope_new(ZyScope *parent);
/* Plain assignment: returns the slot, ZY_SCOPE_SEALED, or -1 when out of memory. */
int zy_scope_declare(ZyScope *scope, const char *name);
/* `seal name = ...`: same results; the name must be new in this scope. */
int zy_scope_declare_sealed(ZyScope *scope, const char *name);
int zy_scope_find(const ZyScope *scope, const char *name);
/* Searches outwards. Sets *owner to the scope that holds the name, or NULL.
 * Marks the symbol captured when it is a local of an enclosing function.
 * Declare all names of a function before resolving its uses. */
int zy_scope_resolve(ZyScope *scope, const char *name, ZyScope **owner);
void zy_scope_free(ZyScope *scope);

#endif
