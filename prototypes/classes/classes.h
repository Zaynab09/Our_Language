#ifndef ZY_CLASSES_H
#define ZY_CLASSES_H

#include "memory/gc.h"
#include "zyron/value.h"

typedef struct ZyClass ZyClass;
typedef struct ZyInstance ZyInstance;

typedef enum {
    ZY_CLASS_OK, ZY_CLASS_BAD_INPUT, ZY_CLASS_OOM, ZY_CLASS_DUPLICATE_BASE,
    ZY_CLASS_INCONSISTENT_MRO, ZY_CLASS_NO_ATTRIBUTE, ZY_CLASS_READ_ONLY,
    ZY_CLASS_NOT_CALLABLE, ZY_CLASS_BAD_ARITY
} ZyClassStatus;

/* self is the implicit receiver (this), excluded from argc. The caller
 * keeps the argument array stable for the call. We root the receiver,
 * closure and object arguments across callbacks. All object values must
 * be live, from the same heap and begin with a ZyObject header. */
typedef ZyClassStatus (*ZyMethod)(ZyInstance *self, ZyValue closure,
                                  const ZyValue *args, size_t argc, ZyValue *out);
typedef ZyClassStatus (*ZyGetter)(ZyInstance *self, ZyValue closure, ZyValue *out);
typedef ZyClassStatus (*ZySetter)(ZyInstance *self, ZyValue closure, ZyValue value);

typedef enum {
    ZY_MEMBER_VALUE, ZY_MEMBER_METHOD, ZY_MEMBER_DESCRIPTOR, ZY_MEMBER_PROPERTY,
    ZY_MEMBER_BYTECODE /* a closure dispatched by the VM on its own call stack */
} ZyMemberKind;

typedef struct {
    ZyMemberKind kind;
    ZyValue value;  /* stored value or closure for the callbacks */
    union {
        ZyMethod method;
        /* A non-data descriptor has only get and can be shadowed.
         * A property wins over instance fields and is read-only without set. */
        struct { ZyGetter get; ZySetter set; } descriptor;
    } as;
} ZyMember;

/* Names are nonempty, NUL-terminated strings. The class copies its name
 * and C3 order. Bases must be distinct live classes from the same heap.
 * Publish a GC root for each result kept across a GC. Class handles trace
 * their ancestors and metaclass. Instances trace their class.
 * A single base passes on its metaclass. Multiple bases are supported
 * only by the C3 prototype for classes without metaclasses. */
ZyClassStatus zy_class_new(ZyHeap *heap, const char *name, ZyClass *const *bases,
                           size_t count, ZyClass **out);

/* Borrowed reference. A missing class or metaclass returns NULL. */
ZyClass *zy_class_metaclass(const ZyClass *cls);
/* Bind the selected metaclass once, before publishing the class. A derived
 * class starts with the parent's selection and can specialize it once.
 * Passing the same selection is idempotent. NULL is only valid when no
 * metaclass is inherited. No allocation or external GC root is needed. */
ZyClassStatus zy_class_set_metaclass(ZyClass *cls, ZyClass *metaclass);
ZyValue zy_class_value(const ZyClass *cls);
ZyGcObject *zy_class_object(const ZyClass *cls);
const char *zy_class_name(const ZyClass *cls);
size_t zy_class_mro_size(const ZyClass *cls);
const ZyClass *zy_class_mro_at(const ZyClass *cls, size_t index);

/* Define copies the name and member, replacing an existing local definition.
 * Raw lookup returns the first definition in C3 order without invoking it. */
ZyClassStatus zy_class_define(ZyClass *cls, const char *name, ZyMember member);
ZyClassStatus zy_class_lookup(const ZyClass *cls, const char *name, ZyMember *out);

/* Invoke the first init method in the MRO. With no init, argc must be zero.
 * A failed constructor leaves *out NULL. The heap reclaims unused objects. */
ZyClassStatus zy_instance_new(ZyClass *cls, const ZyValue *args, size_t argc,
                              ZyInstance **out);
/* Allocate only. The VM invokes a bytecode init in an ordinary frame.
 * Keep the unpublished instance rooted until initialization completes. */
ZyClassStatus zy_instance_allocate(ZyClass *cls, ZyInstance **out);
ZyValue zy_instance_value(const ZyInstance *self);
ZyGcObject *zy_instance_object(const ZyInstance *self);
ZyClass *zy_instance_class(const ZyInstance *self);
/* Resolve a property first, then an instance field, then the winning class
 * member. Missing names return NO_ATTRIBUTE. A stored nil returns OK.
 * Reading a method allocates a ZY_OBJ_METHOD bound to this receiver.
 * Get and call write the result only on success, as in the Value API. */
ZyClassStatus zy_instance_get(ZyInstance *self, const char *name, ZyValue *out);
ZyClassStatus zy_instance_set(ZyInstance *self, const char *name, ZyValue value);
/* Dispatch bound methods only. The VM handles other callable kinds. */
ZyClassStatus zy_attribute_call(ZyValue attribute, const ZyValue *args,
                                size_t argc, ZyValue *out);
/* Unpack a bytecode method without invoking it. Both outputs are optional. */
bool zy_bound_bytecode(ZyValue method, ZyValue *receiver, ZyValue *closure);

/* For a saved ZyValue register its stable address with zy_gc_add_source
 * and this trace function. Remove the root before the address expires. */
void zy_attribute_trace(const void *data, ZyVisit visit, void *context);

#endif
