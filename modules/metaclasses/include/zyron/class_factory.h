#ifndef ZYRON_CLASS_FACTORY_H
#define ZYRON_CLASS_FACTORY_H

#include "zyron/diagnostic.h"
#include "zyron/type_protocol.h"

/* Input references are borrowed for a synchronous call. Namespace is the
 * shared class module's opaque representation, never interpreted here. */
typedef struct ZyClassDeclaration {
    const char *name;
    const ZyClass *const *bases;
    size_t base_count;
    const void *namespace_data;
    ZyDiagnosticSpan span;
} ZyClassDeclaration;

/* Native hooks selected by the class backend; language syntax uses meta=.
 * v0.1 allows zero or one base; the list leaves room for future MRO. */
typedef bool (*ZyMetaBeforeFn)(void *context, const ZyClassDeclaration *decl,
                                ZyError *error);
typedef bool (*ZyMetaAfterFn)(void *context, const ZyClassDeclaration *decl,
                               ZyClass *created, ZyError *error);

typedef struct ZyMetaclassHooks {
    void *context;
    ZyMetaBeforeFn before_create;
    ZyMetaAfterFn after_create;
} ZyMetaclassHooks;

typedef struct ZyClassBackend {
    void *context;
    bool (*create)(void *context, const ZyClassDeclaration *decl,
                   ZyClass **out, ZyError *error);
    void (*discard)(void *context, ZyClass *created);
} ZyClassBackend;

/* On success returns a backend-owned class through out. On failure out is
 * NULL, a diagnostic is propagated, and any provisional class is discarded.
 * Backend must root provisional objects during hooks and not publish them
 * before success. Error is optional; callbacks always receive a valid error. */
bool zy_class_factory_create(const ZyClassBackend *backend,
                             const ZyMetaclassHooks *metaclass,
                             const ZyClassDeclaration *decl,
                             ZyClass **out, ZyError *error);

#endif
