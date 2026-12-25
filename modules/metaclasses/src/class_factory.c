#include "zyron/class_factory.h"

static void zy_factory_fallback(ZyError *error, ZyErrorCode code,
                                ZyDiagnosticSpan span, const char *message)
{
    if (!zy_error_present(error)) {
        zy_error_set(error, code, ZY_PHASE_RUNTIME, span, message);
    } else if (!zy_span_valid(error->span)) {
        error->span = span;
    }
}

bool zy_class_factory_create(const ZyClassBackend *backend,
                             const ZyMetaclassHooks *metaclass,
                             const ZyClassDeclaration *decl,
                             ZyClass **out, ZyError *error)
{
    ZyError local = {0};
    ZyError *result = error != NULL ? error : &local;
    ZyDiagnosticSpan span = decl != NULL ? decl->span : (ZyDiagnosticSpan){0};
    zy_error_clear(result);
    if (out != NULL) {
        *out = NULL;
    }
    if (out == NULL || backend == NULL || backend->create == NULL ||
        backend->discard == NULL) {
        zy_error_set(result, ZY_ERROR_INTERNAL, ZY_PHASE_RUNTIME, span,
                     "class factory requires output, create and discard callbacks");
        return false;
    }
    if (decl == NULL || decl->name == NULL || decl->name[0] == '\0' ||
        (decl->base_count != 0 && decl->bases == NULL)) {
        zy_error_set(result, ZY_ERROR_CLASS, ZY_PHASE_RUNTIME, span,
                     "invalid class declaration");
        return false;
    }
    if (decl->base_count > 1) {
        zy_error_set(result, ZY_ERROR_CLASS, ZY_PHASE_RUNTIME, span,
                     "v0.1 supports only one base class");
        return false;
    }
    for (size_t i = 0; i < decl->base_count; ++i) {
        if (decl->bases[i] == NULL) {
            zy_error_set(result, ZY_ERROR_CLASS, ZY_PHASE_RUNTIME, span,
                         "class declaration contains a null base");
            return false;
        }
    }
    if (metaclass != NULL && metaclass->before_create != NULL) {
        bool ok = metaclass->before_create(metaclass->context, decl, result);
        if (!ok || zy_error_present(result)) {
            zy_factory_fallback(result, ZY_ERROR_METACLASS, span,
                                "metaclass rejected class declaration");
            return false;
        }
    }
    ZyClass *created = NULL;
    bool ok = backend->create(backend->context, decl, &created, result);
    if (!ok || created == NULL || zy_error_present(result)) {
        if (created != NULL) {
            backend->discard(backend->context, created);
        }
        zy_factory_fallback(result, ZY_ERROR_CLASS, span, "class backend failed to create class");
        return false;
    }
    if (metaclass != NULL && metaclass->after_create != NULL) {
        ok = metaclass->after_create(metaclass->context, decl, created, result);
        if (!ok || zy_error_present(result)) {
            backend->discard(backend->context, created);
            zy_factory_fallback(result, ZY_ERROR_METACLASS, span,
                                "metaclass failed to finalize class");
            return false;
        }
    }
    *out = created;
    return true;
}
