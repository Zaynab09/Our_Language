#undef NDEBUG /* keep assert active in Release builds */
#include "zyron/symtable.h"

#include <assert.h>
#include <stdio.h>

static void test_declare_and_find(void)
{
    ZyScope *scope = zy_scope_new(NULL);
    assert(scope != NULL);
    assert(zy_scope_find(scope, "a") == -1);

    assert(zy_scope_declare(scope, "a") == 0);
    assert(zy_scope_declare(scope, "b") == 1);
    assert(zy_scope_declare(scope, "a") == 0);
    assert(scope->count == 2);

    assert(zy_scope_find(scope, "b") == 1);
    assert(zy_scope_find(scope, "A") == -1);
    assert(zy_scope_find(scope, "zzz") == -1);
    zy_scope_free(scope);
}

static void test_growth_and_name_copy(void)
{
    ZyScope *scope = zy_scope_new(NULL);
    assert(scope != NULL);

    char name[16];
    for (int i = 0; i < 100; i++) {
        snprintf(name, sizeof(name), "v%d", i);
        assert(zy_scope_declare(scope, name) == i);
    }
    for (int i = 0; i < 100; i++) {
        snprintf(name, sizeof(name), "v%d", i);
        assert(zy_scope_find(scope, name) == i);
    }
    zy_scope_free(scope);
}

static void test_nested_scopes(void)
{
    ZyScope *global = zy_scope_new(NULL);
    ZyScope *outer = zy_scope_new(global);
    ZyScope *inner = zy_scope_new(outer);
    assert(global != NULL && outer != NULL && inner != NULL);

    assert(zy_scope_declare(global, "x") == 0);
    assert(zy_scope_declare(global, "g") == 1);
    assert(zy_scope_declare(outer, "y") == 0);
    assert(zy_scope_declare(inner, "z") == 0);

    ZyScope *owner = NULL;
    assert(zy_scope_resolve(inner, "z", &owner) == 0 && owner == inner);
    assert(zy_scope_resolve(inner, "y", &owner) == 0 && owner == outer);
    assert(zy_scope_resolve(inner, "g", &owner) == 1 && owner == global);
    assert(zy_scope_resolve(inner, "zzz", &owner) == -1 && owner == NULL);

    /* Inner names are not visible from outside. */
    assert(zy_scope_resolve(outer, "z", &owner) == -1 && owner == NULL);

    /* A local x hides the global one without changing it. */
    assert(zy_scope_declare(inner, "x") == 1);
    assert(zy_scope_resolve(inner, "x", &owner) == 1 && owner == inner);
    assert(zy_scope_resolve(outer, "x", &owner) == 0 && owner == global);

    zy_scope_free(inner);
    zy_scope_free(outer);
    zy_scope_free(global);
}

static void test_sealed(void)
{
    ZyScope *global = zy_scope_new(NULL);
    ZyScope *func = zy_scope_new(global);
    assert(global != NULL && func != NULL);

    assert(zy_scope_declare(global, "x") == 0);
    assert(zy_scope_declare_sealed(global, "PI") == 1);
    assert(zy_scope_declare(global, "PI") == ZY_SCOPE_SEALED);
    assert(zy_scope_declare_sealed(global, "PI") == ZY_SCOPE_SEALED);
    assert(zy_scope_declare_sealed(global, "x") == ZY_SCOPE_SEALED);
    assert(global->count == 2);

    /* Reading is allowed, and so is a separate local with the same name. */
    ZyScope *owner = NULL;
    assert(zy_scope_resolve(func, "PI", &owner) == 1 && owner == global);
    assert(zy_scope_declare(func, "PI") == 0);

    zy_scope_free(func);
    zy_scope_free(global);
}

static void test_captured(void)
{
    /* make_multiplier(factor) with a nested multiply(x) */
    ZyScope *global = zy_scope_new(NULL);
    ZyScope *outer = zy_scope_new(global);
    ZyScope *inner = zy_scope_new(outer);
    assert(global != NULL && outer != NULL && inner != NULL);

    int g = zy_scope_declare(global, "g");
    int factor = zy_scope_declare(outer, "factor");
    int unused = zy_scope_declare(outer, "unused");
    int x = zy_scope_declare(inner, "x");

    ZyScope *owner = NULL;
    assert(zy_scope_resolve(outer, "factor", &owner) == factor);
    assert(!outer->symbols[factor].captured);

    assert(zy_scope_resolve(inner, "factor", &owner) == factor);
    assert(zy_scope_resolve(inner, "x", &owner) == x);
    assert(zy_scope_resolve(inner, "g", &owner) == g);

    assert(outer->symbols[factor].captured);
    assert(!outer->symbols[unused].captured);
    assert(!inner->symbols[x].captured);
    assert(!global->symbols[g].captured);

    zy_scope_free(inner);
    zy_scope_free(outer);
    zy_scope_free(global);
}

/* Scope rules approved for v0.1, see LANGUAGE_SPEC.md 4.3 and 8.2. */
static void test_nested_assignment_is_local(void)
{
    ZyScope *global = zy_scope_new(NULL);
    ZyScope *outer = zy_scope_new(global);
    ZyScope *inner = zy_scope_new(outer);
    assert(global != NULL && outer != NULL && inner != NULL);

    assert(zy_scope_declare(outer, "a") == 0);
    assert(zy_scope_declare(outer, "x") == 1);
    assert(zy_scope_declare(inner, "x") == 0);

    ZyScope *owner = NULL;
    assert(zy_scope_resolve(inner, "x", &owner) == 0 && owner == inner);
    assert(zy_scope_resolve(outer, "x", &owner) == 1 && owner == outer);
    assert(outer->count == 2 && !outer->symbols[1].captured);

    zy_scope_free(inner);
    zy_scope_free(outer);
    zy_scope_free(global);
}

static void test_seal_is_per_scope(void)
{
    ZyScope *global = zy_scope_new(NULL);
    ZyScope *first = zy_scope_new(global);
    ZyScope *second = zy_scope_new(global);
    assert(global != NULL && first != NULL && second != NULL);

    assert(zy_scope_declare_sealed(global, "x") == 0);
    assert(zy_scope_declare_sealed(global, "x") == ZY_SCOPE_SEALED);

    /* Other scopes may use the name, sealed or not. */
    assert(zy_scope_declare_sealed(first, "x") == 0);
    assert(zy_scope_declare_sealed(first, "x") == ZY_SCOPE_SEALED);
    assert(zy_scope_declare(first, "x") == ZY_SCOPE_SEALED);
    assert(zy_scope_declare(second, "x") == 0);
    assert(zy_scope_declare(second, "x") == 0);

    assert(global->symbols[0].sealed && first->symbols[0].sealed);
    assert(!second->symbols[0].sealed);

    zy_scope_free(second);
    zy_scope_free(first);
    zy_scope_free(global);
}

int main(void)
{
    test_declare_and_find();
    test_growth_and_name_copy();
    test_nested_scopes();
    test_sealed();
    test_captured();
    test_nested_assignment_is_local();
    test_seal_is_per_scope();
    zy_scope_free(NULL);
    puts("symtable: 7 tests passed");
    return 0;
}
