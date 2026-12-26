#include "zyron/symtable.h"

#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

size_t zy_next_capacity(size_t capacity, size_t first, size_t item_size)
{
    size_t next = capacity == 0 ? first : capacity * 2;
    return item_size == 0 || capacity > INT_MAX / 2 || next > INT_MAX ||
                   next > SIZE_MAX / item_size
               ? 0
               : next;
}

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

bool zy_scope_annotate(ZyScope *scope, int slot, ZyType type)
{
    ZySymbol *symbol = &scope->symbols[slot];
    if (symbol->annotated) {
        return symbol->type == type;
    }
    symbol->annotated = true;
    symbol->type = type;
    return true;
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
        size_t capacity =
            zy_next_capacity(scope->capacity, 8, sizeof(*scope->symbols));
        if (capacity == 0) {
            return -1;
        }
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

static int add_capture(ZyScope *scope, int index, bool from_local)
{
    for (size_t i = 0; i < scope->capture_count; i++) {
        if (scope->captures[i].index == index &&
            scope->captures[i].from_local == from_local) {
            return (int)i;
        }
    }

    if (scope->capture_count == scope->capture_capacity) {
        size_t capacity =
            zy_next_capacity(scope->capture_capacity, 4, sizeof(*scope->captures));
        if (capacity == 0) {
            return ZY_SCOPE_NO_MEMORY;
        }
        ZyCapture *captures =
            realloc(scope->captures, capacity * sizeof(*captures));
        if (captures == NULL) {
            return ZY_SCOPE_NO_MEMORY;
        }
        scope->captures = captures;
        scope->capture_capacity = capacity;
    }

    scope->captures[scope->capture_count] =
        (ZyCapture){.index = index, .from_local = from_local};
    return (int)scope->capture_count++;
}

int zy_scope_capture(ZyScope *scope, const char *name)
{
    ZyScope *parent = scope->parent;
    if (parent == NULL || parent->parent == NULL) {
        return -1; /* only globals are left outside */
    }

    int slot = zy_scope_find(parent, name);
    if (slot != -1) {
        parent->symbols[slot].captured = true;
        return add_capture(scope, slot, true);
    }

    int index = zy_scope_capture(parent, name);
    return index < 0 ? index : add_capture(scope, index, false);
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
    free(scope->captures);
    free(scope);
}
