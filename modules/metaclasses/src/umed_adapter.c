#include "zyron/umed_adapter.h"

typedef struct ZyMetaBackendContext {
    ZyHeap *heap;
    const ZyMetaClassSpec *spec;
    ZyClass *selected_meta;
} ZyMetaBackendContext;

ZyErrorCode zy_meta_class_status_error(ZyClassStatus status,
                                       ZyDiagnosticSpan span, ZyError *error)
{
    ZyErrorCode code;
    const char *message;
    switch (status) {
        case ZY_CLASS_OK:
            zy_error_clear(error);
            return ZY_ERROR_NONE;
        case ZY_CLASS_OOM:
            code = ZY_ERROR_MEMORY; message = "class allocation failed"; break;
        case ZY_CLASS_BAD_INPUT:
            code = ZY_ERROR_TYPE; message = "invalid class declaration or member"; break;
        case ZY_CLASS_DUPLICATE_BASE:
            code = ZY_ERROR_TYPE; message = "duplicate base class"; break;
        case ZY_CLASS_INCONSISTENT_MRO:
            code = ZY_ERROR_TYPE; message = "inconsistent class MRO"; break;
        case ZY_CLASS_NO_ATTRIBUTE:
            code = ZY_ERROR_ATTRIBUTE; message = "missing class attribute"; break;
        case ZY_CLASS_READ_ONLY:
            code = ZY_ERROR_ATTRIBUTE; message = "read-only class attribute"; break;
        case ZY_CLASS_NOT_CALLABLE:
            code = ZY_ERROR_TYPE; message = "class member is not callable"; break;
        case ZY_CLASS_BAD_ARITY:
            code = ZY_ERROR_TYPE; message = "incorrect number of arguments"; break;
        default:
            code = ZY_ERROR_INTERNAL; message = "unexpected class backend status"; break;
    }
    zy_error_set(error, code, ZY_PHASE_RUNTIME, span, message);
    return code;
}

static bool zy_meta_hold_value(ZyHeap *heap, ZyValue value)
{
    switch (value.tag) {
        case ZY_VALUE_OBJECT: return zy_gc_retain(heap, value.as.object);
        case ZY_VALUE_NIL: case ZY_VALUE_WHOLE: case ZY_VALUE_REAL:
        case ZY_VALUE_LOGIC: case ZY_VALUE_RUNE: case ZY_VALUE_OCTET:
            return true;
        default: return false;
    }
}

static void zy_meta_release_value(ZyHeap *heap, ZyValue value)
{
    if (value.tag == ZY_VALUE_OBJECT) {
        (void)zy_gc_release(heap, value.as.object);
    }
}

static bool zy_meta_backend_create(void *context, const ZyClassDeclaration *decl,
                                   ZyClass **out, ZyError *error)
{
    ZyMetaBackendContext *ctx = context;
    const ZyMetaClassSpec *spec = ctx->spec;
    ZyClass *base = spec->base, *created = NULL;
    ZyClassStatus status = zy_class_new(ctx->heap, decl->name,
                                       base != NULL ? &base : NULL,
                                       base != NULL ? 1u : 0u, &created);
    if (status != ZY_CLASS_OK) {
        zy_meta_class_status_error(status, decl->span, error);
        return false;
    }
    /* zy_class_new does not collect. Acquire an external reference before
     * defining the members or invoking any hook. */
    if (created == NULL || !zy_gc_retain(ctx->heap, zy_class_object(created))) {
        zy_error_set(error, ZY_ERROR_INTERNAL, ZY_PHASE_RUNTIME, decl->span,
                     "cannot retain new class");
        return false;
    }
    /* The factory owns rollback from this point, including partial namespace. */
    *out = created;
    status = zy_class_set_metaclass(created, ctx->selected_meta);
    if (status != ZY_CLASS_OK) {
        zy_meta_class_status_error(status, decl->span, error);
        return false;
    }
    for (size_t i = 0; i < spec->member_count; ++i) {
        status = zy_class_define(created, spec->members[i].name, spec->members[i].member);
        if (status != ZY_CLASS_OK) {
            zy_meta_class_status_error(status, decl->span, error);
            return false;
        }
    }
    return true;
}

static void zy_meta_backend_discard(void *context, ZyClass *created)
{
    ZyMetaBackendContext *ctx = context;
    (void)zy_meta_class_release(ctx->heap, created);
}

bool zy_meta_class_release(ZyHeap *heap, const ZyClass *cls)
{
    return heap != NULL && cls != NULL &&
           zy_gc_release(heap, zy_class_object(cls));
}

ZyClass *zy_meta_class_view(ZyValue value)
{
    if (value.tag != ZY_VALUE_OBJECT || value.as.object == NULL) {
        return NULL;
    }
    ZyObject *payload = zy_gc_data(value.as.object);
    return payload != NULL && payload->kind == ZY_OBJ_CLASS ? (ZyClass *)payload : NULL;
}

ZyTypeMatch zy_meta_class_compatible(void *context, const ZyClass *expected,
                                     const ZyClass *actual)
{
    (void)context;
    if (expected == NULL || actual == NULL) {
        return ZY_META_TYPE_DEFERRED;
    }
    for (size_t i = 0, count = zy_class_mro_size(actual); i < count; ++i) {
        if (zy_class_mro_at(actual, i) == expected) {
            return ZY_META_TYPE_YES;
        }
    }
    return ZY_META_TYPE_NO;
}

bool zy_meta_class_create(ZyHeap *heap, const ZyMetaClassSpec *spec,
                          ZyMetaResolveFn resolve, void *context,
                          ZyClass **out, ZyError *error)
{
    ZyError local = {0};
    ZyError *result = error != NULL ? error : &local;
    ZyDiagnosticSpan span = spec != NULL ? spec->span : (ZyDiagnosticSpan){0};
    zy_error_clear(result);
    if (out != NULL) {
        *out = NULL;
    }
    if (heap == NULL || out == NULL || spec == NULL) {
        zy_error_set(result, ZY_ERROR_INTERNAL, ZY_PHASE_RUNTIME, span,
                     "class creation requires heap, specification and output");
        return false;
    }
    if (spec->name == NULL || spec->name[0] == '\0' ||
        (spec->member_count != 0 && spec->members == NULL) ||
        spec->member_count > SIZE_MAX / sizeof(*spec->members)) {
        zy_error_set(result, ZY_ERROR_TYPE, ZY_PHASE_RUNTIME, span,
                     "invalid class declaration");
        return false;
    }
    for (size_t i = 0; i < spec->member_count; ++i) {
        if (spec->members[i].name == NULL || spec->members[i].name[0] == '\0') {
            zy_error_set(result, ZY_ERROR_TYPE, ZY_PHASE_RUNTIME, span,
                         "invalid class member name");
            return false;
        }
    }
    bool base_held = false, meta_held = false, inherited_held = false, ok = false;
    size_t members_held = 0;
    ZyClass *inherited = NULL;
    if (spec->base != NULL) {
        if (!zy_gc_retain(heap, zy_class_object(spec->base))) {
            goto invalid_root;
        }
        base_held = true;
        inherited = zy_class_metaclass(spec->base);
    }
    if (spec->metaclass != NULL) {
        if (!zy_gc_retain(heap, zy_class_object(spec->metaclass))) {
            goto invalid_root;
        }
        meta_held = true;
    }
    /* Keep the former VM-supplied field as an optional consistency check. */
    if (spec->inherited_metaclass != NULL && spec->inherited_metaclass != inherited) {
        zy_error_set(result, ZY_ERROR_INTERNAL, ZY_PHASE_RUNTIME, span,
                     "inherited metaclass does not match base class");
        goto cleanup;
    }
    if (inherited != NULL) {
        if (!zy_gc_retain(heap, zy_class_object(inherited))) {
            goto invalid_root;
        }
        inherited_held = true;
    }
    /* Check compatibility before calling the resolver or any user hook. */
    if (spec->metaclass != NULL && inherited != NULL &&
        zy_meta_class_compatible(NULL, inherited,
                                 spec->metaclass) != ZY_META_TYPE_YES) {
        zy_error_set(result, ZY_ERROR_METACLASS, ZY_PHASE_RUNTIME, span,
                     "explicit metaclass must be the inherited metaclass or its descendant");
        goto cleanup;
    }
    ZyClass *selected_meta = spec->metaclass != NULL ? spec->metaclass
                                                    : inherited;
    for (; members_held < spec->member_count; ++members_held) {
        if (!zy_meta_hold_value(heap, spec->members[members_held].member.value)) {
            goto invalid_root;
        }
    }
    ZyMetaclassHooks hooks = {0};
    if (selected_meta != NULL) {
        if (resolve == NULL || !resolve(context, selected_meta, &hooks, result) ||
            zy_error_present(result)) {
            if (!zy_error_present(result)) {
                zy_error_set(result, ZY_ERROR_METACLASS, ZY_PHASE_RUNTIME, span,
                             "cannot resolve selected metaclass");
            } else if (!zy_span_valid(result->span)) {
                result->span = span;
            }
            goto cleanup;
        }
    }
    const ZyClass *base = spec->base;
    ZyMetaNamespace namespace_view = {
        .members = spec->members, .count = spec->member_count
    };
    ZyClassDeclaration decl = {
        .name = spec->name,
        .bases = base != NULL ? &base : NULL,
        .base_count = base != NULL ? 1u : 0u,
        .namespace_data = &namespace_view,
        .span = span
    };
    ZyMetaBackendContext backend_context = {.heap = heap, .spec = spec,
                                           .selected_meta = selected_meta};
    ZyClassBackend backend = {
        .context = &backend_context,
        .create = zy_meta_backend_create,
        .discard = zy_meta_backend_discard
    };
    ok = zy_class_factory_create(&backend, selected_meta != NULL ? &hooks : NULL,
                                 &decl, out, result);
    goto cleanup;

invalid_root:
    zy_error_set(result, ZY_ERROR_TYPE, ZY_PHASE_RUNTIME, span,
                 "class inputs must be live values belonging to the same heap");
cleanup:
    for (size_t i = 0; i < members_held; ++i) {
        zy_meta_release_value(heap, spec->members[i].member.value);
    }
    if (inherited_held) {
        (void)zy_meta_class_release(heap, inherited);
    }
    if (meta_held) {
        (void)zy_meta_class_release(heap, spec->metaclass);
    }
    if (base_held) {
        (void)zy_meta_class_release(heap, spec->base);
    }
    return ok;
}
