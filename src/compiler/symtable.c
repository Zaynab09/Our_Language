#include "zyron/symtable.h"

#include <stdlib.h>
#include <string.h>

ZyScope *zy_scope_new(ZyScope *parent)
{
    ZyScope *scope = calloc(1, sizeof(*scope));
    if (scope != NULL) {
        scope->parent = parent;
    }
    return scope;
}

int zy_scope_find(const ZyScope *scope, const char *name)
{
    for (size_t i = 0; i < scope->count; i++) {
        if (strcmp(scope->symbols[i].name, name) == 0) {
            return scope->symbols[i].slot;
        }
    }
    return -1;
}

int zy_scope_resolve(ZyScope *scope, const char *name, ZyScope **owner)
{
    for (ZyScope *s = scope; s != NULL; s = s->parent) {
        int slot = zy_scope_find(s, name);
        if (slot != -1) {
            /* Globals outlive every call, so they never need a cell. */
            if (s != scope && s->parent != NULL) {
                s->symbols[slot].captured = true;
            }
            *owner = s;
            return slot;
        }
    }
    *owner = NULL;
    return -1;
}

/* Adds a name that is not in the scope yet. */
static int add_symbol(ZyScope *scope, const char *name, bool sealed)
{
    if (scope->count == scope->capacity) {
        size_t capacity = scope->capacity == 0 ? 8 : scope->capacity * 2;
        ZySymbol *symbols = realloc(scope->symbols, capacity * sizeof(*symbols));
        if (symbols == NULL) {
            return -1;
        }
        scope->symbols = symbols;
        scope->capacity = capacity;
    }

    /* Copy the name: the caller's buffer may not outlive the scope. */
    size_t size = strlen(name) + 1;
    char *copy = malloc(size);
    if (copy == NULL) {
        return -1;
    }
    memcpy(copy, name, size);

    int slot = (int)scope->count;
    scope->symbols[scope->count++] =
        (ZySymbol){.name = copy, .slot = slot, .sealed = sealed};
    return slot;
}

int zy_scope_declare(ZyScope *scope, const char *name)
{
    int slot = zy_scope_find(scope, name);
    if (slot == -1) {
        return add_symbol(scope, name, false);
    }
    return scope->symbols[slot].sealed ? ZY_SCOPE_SEALED : slot;
}

int zy_scope_declare_sealed(ZyScope *scope, const char *name)
{
    if (zy_scope_find(scope, name) != -1) {
        return ZY_SCOPE_SEALED;
    }
    return add_symbol(scope, name, true);
}

void zy_scope_free(ZyScope *scope)
{
    if (scope == NULL) {
        return;
    }
    for (size_t i = 0; i < scope->count; i++) {
        free(scope->symbols[i].name);
    }
    free(scope->symbols);
    free(scope);
}
