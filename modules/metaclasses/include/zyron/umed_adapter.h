#ifndef ZYRON_UMED_ADAPTER_H
#define ZYRON_UMED_ADAPTER_H

#include "zyron/class_factory.h"
#include "classes.h" /* Umed's prototypes/classes API, provided by the build */

typedef struct ZyMetaMember {
    const char *name;
    ZyMember member;
} ZyMetaMember;

/* namespace_data in the factory declaration points to this borrowed view. */
typedef struct ZyMetaNamespace {
    const ZyMetaMember *members;
    size_t count;
} ZyMetaNamespace;

typedef struct ZyMetaClassSpec {
    const char *name;
    ZyClass *base; /* NULL, or one direct base (v0.1) */
    const ZyMetaMember *members;
    size_t member_count;
    ZyClass *metaclass; /* explicit meta=, NULL when omitted */
    ZyClass *inherited_metaclass; /* optional assertion of base's stored meta; normally NULL */
    ZyDiagnosticSpan span;
} ZyMetaClassSpec;

/* VM resolves the selected metaclass to synchronous native hook bridges.
 * It owns the interpretation of language methods; it must root any state
 * captured by the returned hooks until the creation call ends. */
typedef bool (*ZyMetaResolveFn)(void *context, ZyClass *metaclass,
                                ZyMetaclassHooks *hooks, ZyError *error);

/* Inputs (including name/member array) are live, stable and borrowed until
 * return. This routine retains the base, metaclass and each object member
 * before any callback. The inherited metaclass is read from the base using
 * Umed's GC-traced accessor and bound before after_create. It is used when explicit meta is
 * omitted; replacement must be the same class or a descendant (MRO).
 * Conflict returns MetaclassError before resolution or hooks. On success *out owns one external GC reference: publish
 * to a traced root, then call zy_meta_class_release. On failure *out is NULL
 * and all acquired external references are released. The heap reclaims
 * discarded objects. Hooks may not publish or retain a provisional class. */
bool zy_meta_class_create(ZyHeap *heap, const ZyMetaClassSpec *spec,
                          ZyMetaResolveFn resolve, void *context,
                          ZyClass **out, ZyError *error);
bool zy_meta_class_release(ZyHeap *heap, const ZyClass *cls);

/* Central class-status translation; OK clears error, unknown is internal.
 * This preserves the supplied span; allocation is never required. */
ZyErrorCode zy_meta_class_status_error(ZyClassStatus status,
                                       ZyDiagnosticSpan span, ZyError *error);

/* Live shared class value -> borrowed class; NULL for any other object kind. */
ZyClass *zy_meta_class_view(ZyValue value);

/* Class ancestry callback for zy_meta_type_match; uses Umed's MRO only. */
ZyTypeMatch zy_meta_class_compatible(void *context,
                                     const ZyClass *expected,
                                     const ZyClass *actual);

#endif
