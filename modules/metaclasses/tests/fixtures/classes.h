#ifndef ZY_CLASSES_TEST_FIXTURE_H
#define ZY_CLASSES_TEST_FIXTURE_H
/* Test-only subset of Umed's declarations, commit 6a8236c; never production. */
#include "memory/gc.h"
#include "zyron/value.h"
typedef struct ZyClass ZyClass;
typedef struct ZyInstance ZyInstance;
typedef enum {
    ZY_CLASS_OK, ZY_CLASS_BAD_INPUT, ZY_CLASS_OOM, ZY_CLASS_DUPLICATE_BASE,
    ZY_CLASS_INCONSISTENT_MRO, ZY_CLASS_NO_ATTRIBUTE, ZY_CLASS_READ_ONLY,
    ZY_CLASS_NOT_CALLABLE, ZY_CLASS_BAD_ARITY
} ZyClassStatus;
typedef ZyClassStatus (*ZyMethod)(ZyInstance *, ZyValue, const ZyValue *, size_t, ZyValue *);
typedef ZyClassStatus (*ZyGetter)(ZyInstance *, ZyValue, ZyValue *);
typedef ZyClassStatus (*ZySetter)(ZyInstance *, ZyValue, ZyValue);
typedef enum { ZY_MEMBER_VALUE, ZY_MEMBER_METHOD, ZY_MEMBER_DESCRIPTOR, ZY_MEMBER_PROPERTY } ZyMemberKind;
typedef struct {
    ZyMemberKind kind;
    ZyValue value;
    union {
        ZyMethod method;
        struct { ZyGetter get; ZySetter set; } descriptor;
    } as;
} ZyMember;
ZyClassStatus zy_class_new(ZyHeap *, const char *, ZyClass *const *, size_t, ZyClass **);
ZyClass *zy_class_metaclass(const ZyClass *);
ZyClassStatus zy_class_set_metaclass(ZyClass *, ZyClass *);
ZyValue zy_class_value(const ZyClass *);
ZyGcObject *zy_class_object(const ZyClass *);
const char *zy_class_name(const ZyClass *);
size_t zy_class_mro_size(const ZyClass *);
const ZyClass *zy_class_mro_at(const ZyClass *, size_t);
ZyClassStatus zy_class_define(ZyClass *, const char *, ZyMember);
ZyClassStatus zy_class_lookup(const ZyClass *, const char *, ZyMember *);
#endif
