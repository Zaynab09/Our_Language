#include "zyron/umed_adapter.h"

#ifndef ZYRON_REAL_UMED_TEST
#include "mock_runtime.h"
#endif
#include <stdio.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); return false; } } while (0)

static ZyClass *plain(ZyHeap *heap, const char *name)
{
    ZyClass *out = NULL;
    ZyMetaClassSpec spec = {.name = name};
    return zy_meta_class_create(heap, &spec, NULL, NULL, &out, NULL) ? out : NULL;
}

static size_t refs(const ZyClass *cls)
{
    return zy_gc_external_refcount(zy_class_object(cls));
}

static bool collect(ZyHeap *heap)
{
#ifdef ZYRON_REAL_UMED_TEST
    return zy_gc_collect(heap, NULL);
#else
    (void)heap;
    return true; /* Mock tests verify refcounts, not actual collection. */
#endif
}

static bool test_umed_plain(ZyHeap *heap)
{
    ZyClass *base = plain(heap, "Base");
    CHECK(base != NULL && refs(base) == 1);
    CHECK(zy_class_define(base, "inherited", (ZyMember){.kind=ZY_MEMBER_VALUE, .value=zy_whole(7)}) == ZY_CLASS_OK);
    ZyMetaMember members[] = {
        {.name="x", .member={.kind=ZY_MEMBER_VALUE, .value=zy_whole(1)}},
        {.name="x", .member={.kind=ZY_MEMBER_VALUE, .value=zy_whole(2)}}
    };
    ZyMetaClassSpec spec = {.name="Child", .base=base, .members=members, .member_count=2};
    ZyClass *child = NULL;
    ZyError error;
    CHECK(zy_meta_class_create(heap, &spec, NULL, NULL, &child, &error));
    CHECK(child != NULL && refs(child) == 1 && refs(base) == 1);
    CHECK(!zy_error_present(&error));
    CHECK(strcmp(zy_class_name(child), "Child") == 0);
    CHECK(zy_meta_class_view(zy_class_value(child)) == child);
    CHECK(zy_meta_class_view(zy_whole(1)) == NULL);
    CHECK(zy_meta_class_view(zy_from_object(NULL)) == NULL);
    ZyMember member;
    CHECK(zy_class_lookup(child, "x", &member) == ZY_CLASS_OK && member.value.as.whole == 2);
    CHECK(zy_class_lookup(child, "inherited", &member) == ZY_CLASS_OK && member.value.as.whole == 7);
    CHECK(zy_meta_class_compatible(NULL, base, child) == ZY_META_TYPE_YES);
    CHECK(zy_meta_class_compatible(NULL, child, base) == ZY_META_TYPE_NO);
    CHECK(zy_meta_type_match((ZyTypeRef){ZY_META_TYPE_INSTANCE, base},
                            (ZyTypeRef){ZY_META_TYPE_INSTANCE, child},
                            zy_meta_class_compatible, NULL) == ZY_META_TYPE_YES);
    CHECK(zy_meta_class_release(heap, base));
    CHECK(collect(heap));
    CHECK(zy_class_lookup(child, "inherited", &member) == ZY_CLASS_OK && member.value.as.whole == 7);
#ifdef ZYRON_REAL_UMED_TEST
    /* Simulate VM publication to a traced root before dropping the native ref. */
    ZyGcObject *root = zy_class_object(child);
    CHECK(zy_gc_add_root(heap, &root));
    CHECK(zy_meta_class_release(heap, child));
    CHECK(collect(heap));
    CHECK(zy_class_lookup(child, "inherited", &member) == ZY_CLASS_OK);
    CHECK(zy_gc_remove_root(heap, &root));
    CHECK(collect(heap) && zy_heap_count(heap) == 0);
#else
    CHECK(zy_meta_class_release(heap, child));
    CHECK(collect(heap));
#endif
    return true;
}

typedef struct HookContext {
    ZyHeap *heap;
    ZyClass *base, *meta, *member_class, *provisional;
    unsigned stage;
    unsigned reject_at;
} HookContext;

static bool check_inputs(HookContext *ctx)
{
    return refs(ctx->base) > 0 && refs(ctx->meta) > 0 && refs(ctx->member_class) > 0;
}

static bool before(void *context, const ZyClassDeclaration *decl, ZyError *error)
{
    (void)error;
    HookContext *ctx = context;
    const ZyMetaNamespace *ns = decl->namespace_data;
    CHECK(ctx->stage == 1 && check_inputs(ctx));
    CHECK(ns != NULL && ns->count == 1 && strcmp(ns->members[0].name, "payload") == 0);
    CHECK(collect(ctx->heap));
    ctx->stage = 2;
    return ctx->reject_at != 2;
}

static bool after(void *context, const ZyClassDeclaration *decl, ZyClass *created, ZyError *error)
{
    (void)decl;
    HookContext *ctx = context;
    CHECK(ctx->stage == 2 && check_inputs(ctx));
    CHECK(refs(created) == 1);
    CHECK(zy_class_metaclass(created) == ctx->meta);
    ctx->provisional = created;
    CHECK(collect(ctx->heap));
    ZyMember member;
    CHECK(zy_class_lookup(created, "payload", &member) == ZY_CLASS_OK);
    CHECK(zy_meta_class_view(member.value) == ctx->member_class);
    ctx->stage = 3;
    if (ctx->reject_at == 3) {
        zy_error_set(error, ZY_ERROR_VALUE, ZY_PHASE_RUNTIME, (ZyDiagnosticSpan){0}, "hook rejection");
        return false;
    }
    return zy_class_define(created, "finalized",
                           (ZyMember){.kind=ZY_MEMBER_VALUE, .value=zy_whole(42)}) == ZY_CLASS_OK;
}

static bool resolve(void *context, ZyClass *meta, ZyMetaclassHooks *hooks, ZyError *error)
{
    (void)error;
    HookContext *ctx = context;
    CHECK(ctx->stage == 0 && meta == ctx->meta && check_inputs(ctx));
    CHECK(collect(ctx->heap));
    ctx->stage = 1;
    *hooks = (ZyMetaclassHooks){.context=ctx, .before_create=before, .after_create=after};
    return ctx->reject_at != 1;
}

static bool setup_hooks(ZyHeap *heap, HookContext *ctx, ZyMetaMember *member, ZyMetaClassSpec *spec)
{
    *ctx = (HookContext){.heap=heap, .base=plain(heap, "Base"),
                         .meta=plain(heap, "Meta"), .member_class=plain(heap, "Payload")};
    CHECK(ctx->base != NULL && ctx->meta != NULL && ctx->member_class != NULL);
    *member = (ZyMetaMember){.name="payload", .member={.kind=ZY_MEMBER_VALUE,
                            .value=zy_class_value(ctx->member_class)}};
    *spec = (ZyMetaClassSpec){.name="Child", .base=ctx->base, .metaclass=ctx->meta,
                            .members=member, .member_count=1,
                            .span={.source_id=8,.start_byte=5,.end_byte=10,
                                   .line=1,.column=6,.end_line=1,.end_column=11}};
    return true;
}

static bool test_umed_hooks(ZyHeap *heap)
{
    HookContext ctx;
    ZyMetaMember member;
    ZyMetaClassSpec spec;
    CHECK(setup_hooks(heap, &ctx, &member, &spec));
    /* Deliberately remove existing external refs, but do not collect until
     * the adapter has taken ownership of all the inputs. */
    CHECK(zy_meta_class_release(heap, ctx.base));
    CHECK(zy_meta_class_release(heap, ctx.meta));
    CHECK(zy_meta_class_release(heap, ctx.member_class));
    ZyClass *out = NULL;
    CHECK(zy_meta_class_create(heap, &spec, resolve, &ctx, &out, NULL));
    CHECK(out == ctx.provisional && refs(out) == 1 && ctx.stage == 3);
    CHECK(refs(ctx.base) == 0 && refs(ctx.meta) == 0 && refs(ctx.member_class) == 0);
    CHECK(collect(heap));
    CHECK(zy_class_metaclass(out) == ctx.meta);
    CHECK(strcmp(zy_class_name(zy_class_metaclass(out)), "Meta") == 0);
    ZyMember found;
    CHECK(zy_class_lookup(out, "finalized", &found) == ZY_CLASS_OK && found.value.as.whole == 42);
    CHECK(zy_class_lookup(out, "payload", &found) == ZY_CLASS_OK &&
          zy_meta_class_view(found.value) == ctx.member_class);
    CHECK(zy_meta_class_release(heap, out));
    CHECK(collect(heap));
#ifdef ZYRON_REAL_UMED_TEST
    CHECK(zy_heap_count(heap) == 0);
#endif
    return true;
}

static bool test_umed_rollback(ZyHeap *heap)
{
    HookContext ctx;
    ZyMetaMember member;
    ZyMetaClassSpec spec;
    CHECK(setup_hooks(heap, &ctx, &member, &spec));
    ZyError error;
    ZyClass *out = ctx.base;
    CHECK(!zy_meta_class_create(heap, &spec, NULL, NULL, &out, &error));
    CHECK(out == NULL && error.code == ZY_ERROR_METACLASS);
    for (unsigned stage = 1; stage <= 3; ++stage) {
        ctx.stage = 0;
        ctx.provisional = NULL;
        ctx.reject_at = stage;
        CHECK(!zy_meta_class_create(heap, &spec, resolve, &ctx, &out, &error));
        CHECK(out == NULL && ctx.stage == stage);
        CHECK(error.code == (stage == 3 ? ZY_ERROR_VALUE : ZY_ERROR_METACLASS));
        CHECK(error.span.source_id == 8 && refs(ctx.base) == 1 &&
              refs(ctx.meta) == 1 && refs(ctx.member_class) == 1);
        if (stage == 3) CHECK(ctx.provisional != NULL && refs(ctx.provisional) == 0);
        CHECK(collect(heap));
    }
    ctx.stage = 0; ctx.reject_at = 0;
    member.member.kind = ZY_MEMBER_METHOD; /* NULL method -> Umed rejects it */
    CHECK(!zy_meta_class_create(heap, &spec, resolve, &ctx, &out, &error));
    CHECK(out == NULL && ctx.stage == 2 && error.code == ZY_ERROR_TYPE);
    CHECK(refs(ctx.base) == 1 && refs(ctx.meta) == 1 && refs(ctx.member_class) == 1);
#ifndef ZYRON_REAL_UMED_TEST
    heap->fail = true;
    ctx.stage = 0;
    member.member.kind = ZY_MEMBER_VALUE;
    CHECK(!zy_meta_class_create(heap, &spec, resolve, &ctx, &out, &error));
    CHECK(out == NULL && ctx.stage == 2 && error.code == ZY_ERROR_MEMORY);
    CHECK(refs(ctx.base) == 1 && refs(ctx.meta) == 1 && refs(ctx.member_class) == 1);
    heap->fail = false;
#endif
    CHECK(zy_meta_class_release(heap, ctx.base));
    CHECK(zy_meta_class_release(heap, ctx.meta));
    CHECK(zy_meta_class_release(heap, ctx.member_class));
    CHECK(collect(heap));
#ifdef ZYRON_REAL_UMED_TEST
    CHECK(zy_heap_count(heap) == 0);
#endif
    return true;
}

static bool test_umed_foreign(ZyHeap *heap)
{
    ZyHeap *foreign = zy_heap_create(zy_default_allocator());
    CHECK(foreign != NULL);
    ZyClass *base = plain(heap, "Base"), *other = plain(foreign, "Other");
    bool ok = base != NULL && other != NULL;
    if (ok) {
        ZyMetaMember members[] = {
            {.name="own", .member={.kind=ZY_MEMBER_VALUE, .value=zy_class_value(base)}},
            {.name="foreign", .member={.kind=ZY_MEMBER_VALUE, .value=zy_class_value(other)}}
        };
        ZyMetaClassSpec spec = {.name="Child", .base=base, .members=members, .member_count=2};
        ZyClass *out = NULL;
        ZyError error;
        ok = !zy_meta_class_create(heap, &spec, NULL, NULL, &out, &error) &&
             out == NULL && error.code == ZY_ERROR_TYPE && refs(base) == 1 && refs(other) == 1;
    }
    if (base != NULL) (void)zy_meta_class_release(heap, base);
    if (other != NULL) (void)zy_meta_class_release(foreign, other);
    zy_heap_destroy(foreign);
    CHECK(ok);
    return true;
}

static bool test_umed_metaclass_compatibility(ZyHeap *heap)
{
    HookContext ctx;
    ZyMetaMember member;
    ZyMetaClassSpec spec;
    CHECK(setup_hooks(heap, &ctx, &member, &spec));
    ZyClass *parent_meta = ctx.meta, *sub = NULL, *unknown = plain(heap, "OtherMeta");
    CHECK(unknown != NULL);
    ZyMetaClassSpec meta_spec = {.name="SubMeta", .base=parent_meta};
    CHECK(zy_meta_class_create(heap, &meta_spec, NULL, NULL, &sub, NULL));
    CHECK(zy_meta_class_release(heap, ctx.base));
    CHECK(zy_class_new(heap, "BoundBase", NULL, 0, &ctx.base) == ZY_CLASS_OK);
    CHECK(zy_gc_retain(heap, zy_class_object(ctx.base)));
    CHECK(zy_class_set_metaclass(ctx.base, parent_meta) == ZY_CLASS_OK);
    spec.base = ctx.base;
    ZyClass *out = NULL;
    ZyError error;
    /* Without explicit meta, inherit; then allow same class or its descendant. */
    ZyClass *explicit_choices[] = {NULL, parent_meta, sub};
    for (size_t i = 0; i < sizeof(explicit_choices)/sizeof(explicit_choices[0]); ++i) {
        spec.metaclass = explicit_choices[i];
        ctx.meta = spec.metaclass != NULL ? spec.metaclass : parent_meta;
        ctx.stage = 0;
        CHECK(zy_meta_class_create(heap, &spec, resolve, &ctx, &out, &error));
        CHECK(out != NULL && ctx.stage == 3 && !zy_error_present(&error));
        CHECK(zy_class_metaclass(out) == ctx.meta);
        CHECK(zy_meta_class_release(heap, out));
        CHECK(collect(heap));
    }
    /* Unrelated class, and replacing a descendant with its parent, both fail
     * before even invoking the resolver. Original roots stay unchanged. */
    spec.metaclass = unknown;
    ctx.stage = 0;
    CHECK(!zy_meta_class_create(heap, &spec, resolve, &ctx, &out, &error));
    CHECK(out == NULL && ctx.stage == 0 && error.code == ZY_ERROR_METACLASS);
    CHECK(zy_meta_class_release(heap, ctx.base));
    CHECK(zy_class_new(heap, "SpecializedBase", NULL, 0, &ctx.base) == ZY_CLASS_OK);
    CHECK(zy_gc_retain(heap, zy_class_object(ctx.base)));
    CHECK(zy_class_set_metaclass(ctx.base, sub) == ZY_CLASS_OK);
    spec.base = ctx.base;
    spec.inherited_metaclass = sub;
    spec.metaclass = parent_meta;
    CHECK(!zy_meta_class_create(heap, &spec, resolve, &ctx, &out, &error));
    CHECK(out == NULL && ctx.stage == 0 && error.code == ZY_ERROR_METACLASS);
    spec.inherited_metaclass = parent_meta;
    CHECK(!zy_meta_class_create(heap, &spec, resolve, &ctx, &out, &error));
    CHECK(out == NULL && ctx.stage == 0 && error.code == ZY_ERROR_INTERNAL);
    CHECK(refs(parent_meta) == 1 && refs(sub) == 1 && refs(unknown) == 1);
    CHECK(refs(ctx.base) == 1 && refs(ctx.member_class) == 1);
    CHECK(zy_meta_class_release(heap, parent_meta));
    CHECK(zy_meta_class_release(heap, sub));
    CHECK(zy_meta_class_release(heap, unknown));
    CHECK(zy_meta_class_release(heap, ctx.base));
    CHECK(zy_meta_class_release(heap, ctx.member_class));
    CHECK(collect(heap));
#ifdef ZYRON_REAL_UMED_TEST
    CHECK(zy_heap_count(heap) == 0);
#endif
    return true;
}

static bool test_umed_status(ZyHeap *heap)
{
    (void)heap;
    const struct { ZyClassStatus status; ZyErrorCode code; } cases[] = {
        {ZY_CLASS_OK, ZY_ERROR_NONE}, {ZY_CLASS_BAD_INPUT, ZY_ERROR_TYPE},
        {ZY_CLASS_OOM, ZY_ERROR_MEMORY}, {ZY_CLASS_DUPLICATE_BASE, ZY_ERROR_TYPE},
        {ZY_CLASS_INCONSISTENT_MRO, ZY_ERROR_TYPE}, {ZY_CLASS_NO_ATTRIBUTE, ZY_ERROR_ATTRIBUTE},
        {ZY_CLASS_READ_ONLY, ZY_ERROR_ATTRIBUTE}, {ZY_CLASS_NOT_CALLABLE, ZY_ERROR_TYPE},
        {ZY_CLASS_BAD_ARITY, ZY_ERROR_TYPE}, {(ZyClassStatus)999, ZY_ERROR_INTERNAL}
    };
    ZyDiagnosticSpan span = {.source_id=11};
    for (size_t i = 0; i < sizeof(cases)/sizeof(cases[0]); ++i) {
        ZyError error;
        zy_error_set(&error, ZY_ERROR_RUNTIME, ZY_PHASE_RUNTIME, span, "old");
        CHECK(zy_meta_class_status_error(cases[i].status, span, &error) == cases[i].code);
        CHECK(error.code == cases[i].code);
        CHECK(zy_meta_class_status_error(cases[i].status, span, NULL) == cases[i].code);
        if (cases[i].code != ZY_ERROR_NONE) CHECK(error.span.source_id == 11);
        else CHECK(!zy_error_present(&error));
    }
    return true;
}

int main(int argc, char **argv)
{
    const struct { const char *name; bool (*run)(ZyHeap *); } cases[] = {
        {"umed_plain", test_umed_plain},
        {"umed_hooks", test_umed_hooks},
        {"umed_rollback", test_umed_rollback},
        {"umed_foreign", test_umed_foreign},
        {"umed_metaclass_compatibility", test_umed_metaclass_compatibility},
        {"umed_status", test_umed_status}
    };
    unsigned count = 0;
    for (size_t i = 0; i < sizeof(cases)/sizeof(cases[0]); ++i) {
        if (argc > 1 && strcmp(argv[1], cases[i].name) != 0) continue;
        ZyHeap *heap = zy_heap_create(zy_default_allocator());
        if (heap == NULL) return 1;
        bool passed = cases[i].run(heap);
        zy_heap_destroy(heap);
        if (!passed) return 1;
        ++count;
    }
    return count ? 0 : 2;
}
