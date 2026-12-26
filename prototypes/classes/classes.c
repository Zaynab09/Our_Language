#include "classes.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

struct ZyClass {
    ZyObject header;
    bool metaclass_bound;
    ZyHeap *heap;
    ZyGcObject *object, *members;
    ZyClass *metaclass;
    const char *name;
    size_t count;
    ZyClass *order[];  /* self first, then the merged ancestors */
};

struct ZyInstance {
    ZyObject header;
    ZyGcObject *object, *fields;
    ZyClass *cls;
};

typedef struct {
    ZyObject header;
    ZyInstance *receiver;
    ZyMethod method;
    ZyValue closure;
} ZyBoundMethod;

_Static_assert(offsetof(ZyClass, header) == 0, "class header must be first");
_Static_assert(offsetof(ZyInstance, header) == 0, "instance header must be first");
_Static_assert(offsetof(ZyBoundMethod, header) == 0, "method header must be first");

typedef struct {
    ZyGcObject *next;
    ZyMember member;
    char name[];
} ZyEntry;

static void zy_trace_entry(const void *data, ZyVisit visit, void *context)
{
    const ZyEntry *entry = data;
    visit(entry->next, context);
    zy_attribute_trace(&entry->member.value, visit, context);
}

static void zy_trace_class(const void *data, ZyVisit visit, void *context)
{
    const ZyClass *cls = data;
    visit(cls->members, context);
    visit(zy_class_object(cls->metaclass), context);
    for (size_t i = 1; i < cls->count; ++i) {
        visit(cls->order[i]->object, context);
    }
}

static void zy_trace_instance(const void *data, ZyVisit visit, void *context)
{
    const ZyInstance *self = data;
    visit(self->cls->object, context);
    visit(self->fields, context);
}

static void zy_trace_method(const void *data, ZyVisit visit, void *context)
{
    const ZyBoundMethod *bound = data;
    visit(bound->receiver->object, context);
    zy_attribute_trace(&bound->closure, visit, context);
}

void zy_attribute_trace(const void *data, ZyVisit visit, void *context)
{
    const ZyValue *value = data;
    if (value->tag == ZY_VALUE_OBJECT) {
        visit(value->as.object, context);
    }
}

ZyValue zy_class_value(const ZyClass *cls)
{
    return cls ? zy_from_object(cls->object) : zy_nil();
}

ZyGcObject *zy_class_object(const ZyClass *cls)
{
    return cls ? cls->object : NULL;
}

const char *zy_class_name(const ZyClass *cls)
{
    return cls ? cls->name : NULL;
}

size_t zy_class_mro_size(const ZyClass *cls)
{
    return cls ? cls->count : 0;
}

const ZyClass *zy_class_mro_at(const ZyClass *cls, size_t index)
{
    return cls && index < cls->count ? cls->order[index] : NULL;
}

static bool zy_class_is_subclass(const ZyClass *cls, const ZyClass *base)
{
    if (!cls || !base) {
        return false;
    }
    for (size_t i = 0; i < cls->count; ++i) {
        if (cls->order[i] == base) {
            return true;
        }
    }
    return false;
}

ZyClass *zy_class_metaclass(const ZyClass *cls)
{
    return cls ? cls->metaclass : NULL;
}

ZyClassStatus zy_class_set_metaclass(ZyClass *cls, ZyClass *metaclass)
{
    if (!cls || cls == metaclass || (metaclass && metaclass->heap != cls->heap)) {
        return ZY_CLASS_BAD_INPUT;
    }
    if (cls->metaclass_bound) {
        return cls->metaclass == metaclass ? ZY_CLASS_OK : ZY_CLASS_READ_ONLY;
    }
    /* The adapter reports conflicts before invoking hooks. Also reject a
     * mismatched or missing selection here without changing the class. */
    if (cls->metaclass && !zy_class_is_subclass(metaclass, cls->metaclass)) {
        return ZY_CLASS_BAD_INPUT;
    }
    cls->metaclass = metaclass;
    cls->metaclass_bound = true;
    return ZY_CLASS_OK;
}

ZyValue zy_instance_value(const ZyInstance *self)
{
    return self ? zy_from_object(self->object) : zy_nil();
}

ZyGcObject *zy_instance_object(const ZyInstance *self)
{
    return self ? self->object : NULL;
}

ZyClass *zy_instance_class(const ZyInstance *self)
{
    return self ? self->cls : NULL;
}

typedef struct {
    ZyClass *const *items;
    size_t count;
} ZyOrder;

/* A head is eligible only if no remaining sequence puts another class
 * before it. The final sequence enforces the written order of direct bases. */
static bool zy_in_tail(ZyClass *candidate, const ZyOrder *orders, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        for (size_t j = 1; j < orders[i].count; ++j) {
            if (orders[i].items[j] == candidate) {
                return true;
            }
        }
    }
    return false;
}

static ZyClassStatus zy_merge_orders(ZyOrder *orders, size_t count,
                                      ZyClass **result, size_t *length)
{
    for (;;) {
        bool pending = false;
        ZyClass *head = NULL;
        for (size_t i = 0; i < count; ++i) {
            if (orders[i].count) {
                pending = true;
                if (!zy_in_tail(orders[i].items[0], orders, count)) {
                    head = orders[i].items[0];
                    break;
                }
            }
        }
        if (!head) {
            return pending ? ZY_CLASS_INCONSISTENT_MRO : ZY_CLASS_OK;
        }
        result[(*length)++] = head;
        for (size_t i = 0; i < count; ++i) {
            if (orders[i].count && orders[i].items[0] == head) {
                ++orders[i].items;
                --orders[i].count;
            }
        }
    }
}

static ZyClassStatus zy_store_class(ZyHeap *heap, const char *name,
                                    ZyClass *const *ancestors, size_t count,
                                    ZyClass *metaclass, ZyClass **out)
{
    size_t namesize = strlen(name) + 1;
    if (namesize > SIZE_MAX - sizeof(ZyClass) ||
        count >= (SIZE_MAX - sizeof(ZyClass) - namesize) / sizeof(ZyClass *)) {
        return ZY_CLASS_BAD_INPUT;
    }
    size_t offset = sizeof(ZyClass) + (count + 1) * sizeof(ZyClass *);
    ZyGcObject *object = zy_heap_alloc(heap, offset + namesize, zy_trace_class, NULL);
    if (!object) {
        return ZY_CLASS_OOM;
    }
    ZyClass *cls = zy_gc_data(object);
    char *copy = (char *)cls + offset;
    memcpy(copy, name, namesize);
    *cls = (ZyClass){.header = {ZY_OBJ_CLASS}, .heap = heap, .object = object,
                     .metaclass = metaclass, .name = copy, .count = count + 1};
    cls->order[0] = cls;
    if (count) {
        memcpy(cls->order + 1, ancestors, count * sizeof(*ancestors));
    }
    *out = cls;
    return ZY_CLASS_OK;
}

ZyClassStatus zy_class_new(ZyHeap *heap, const char *name, ZyClass *const *bases,
                           size_t count, ZyClass **out)
{
    if (!out) {
        return ZY_CLASS_BAD_INPUT;
    }
    *out = NULL;
    if (!heap || !name || !*name || (count && !bases) ||
        count >= SIZE_MAX / sizeof(ZyOrder)) {
        return ZY_CLASS_BAD_INPUT;
    }
    size_t capacity = 0;
    for (size_t i = 0; i < count; ++i) {
        if (!bases[i] || bases[i]->heap != heap ||
            (count > 1 && bases[i]->metaclass) ||
            bases[i]->count > SIZE_MAX / sizeof(ZyClass *) - capacity) {
            return ZY_CLASS_BAD_INPUT;
        }
        for (size_t j = 0; j < i; ++j) {
            if (bases[j] == bases[i]) {
                return ZY_CLASS_DUPLICATE_BASE;
            }
        }
        capacity += bases[i]->count;
    }
    if (count <= 1) {
        const ZyClass *base = count ? bases[0] : NULL;
        return zy_store_class(heap, name, base ? base->order : NULL, capacity,
                              zy_class_metaclass(base), out);
    }

    /* Only the temporary merge cursors and result use native storage.
     * An inconsistent hierarchy never enters the managed heap. */
    ZyAllocator scratch = zy_default_allocator();
    ZyOrder *orders = zy_alloc(scratch, (count + 1) * sizeof(*orders));
    ZyClass **merged = zy_alloc(scratch, capacity * sizeof(*merged));
    ZyClassStatus status = ZY_CLASS_OOM;
    if (orders && merged) {
        for (size_t i = 0; i < count; ++i) {
            orders[i] = (ZyOrder){bases[i]->order, bases[i]->count};
        }
        orders[count] = (ZyOrder){bases, count};
        size_t length = 0;
        status = zy_merge_orders(orders, count + 1, merged, &length);
        if (status == ZY_CLASS_OK) {
            status = zy_store_class(heap, name, merged, length, NULL, out);
        }
    }
    zy_free(scratch, merged);
    zy_free(scratch, orders);
    return status;
}

static ZyEntry *zy_find_entry(ZyGcObject *head, const char *name)
{
    while (head) {
        ZyEntry *entry = zy_gc_data(head);
        if (strcmp(entry->name, name) == 0) {
            return entry;
        }
        head = entry->next;
    }
    return NULL;
}

/* The first class defining the name wins, even if a later one has a
 * descriptor. Only the winning definition participates in binding. */
static const ZyMember *zy_find_member(const ZyClass *cls, const char *name)
{
    for (size_t i = 0; i < cls->count; ++i) {
        const ZyEntry *entry = zy_find_entry(cls->order[i]->members, name);
        if (entry) {
            return &entry->member;
        }
    }
    return NULL;
}

/* Only object values are edges in the heap. A failed retain also rejects
 * a NULL handle or an object belonging to another VM. */
static bool zy_hold_value(ZyHeap *heap, ZyValue value)
{
    switch (value.tag) {
    case ZY_VALUE_OBJECT:
        return zy_gc_retain(heap, value.as.object);
    case ZY_VALUE_NIL:
    case ZY_VALUE_WHOLE:
    case ZY_VALUE_REAL:
    case ZY_VALUE_LOGIC:
    case ZY_VALUE_RUNE:
    case ZY_VALUE_OCTET:
        return true;
    default:
        return false;
    }
}

static void zy_release_values(ZyHeap *heap, const ZyValue *values, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        if (values[i].tag == ZY_VALUE_OBJECT) {
            zy_gc_release(heap, values[i].as.object);
        }
    }
}

static bool zy_hold_values(ZyHeap *heap, const ZyValue *values, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        if (!zy_hold_value(heap, values[i])) {
            zy_release_values(heap, values, i);
            return false;
        }
    }
    return true;
}

static bool zy_valid_value(ZyHeap *heap, ZyValue value)
{
    if (!zy_hold_value(heap, value)) {
        return false;
    }
    zy_release_values(heap, &value, 1);
    return true;
}

static ZyClassStatus zy_store_member(ZyHeap *heap, ZyGcObject **head,
                                     const char *name, ZyMember member)
{
    /* Validate ownership through the public GC API, without retaining a
     * permanent root. Fields, including cycles, are ordinary traced edges. */
    if (!zy_valid_value(heap, member.value)) {
        return ZY_CLASS_BAD_INPUT;
    }
    ZyEntry *entry = zy_find_entry(*head, name);
    if (entry) {
        entry->member = member;
        return ZY_CLASS_OK;
    }

    size_t bytes = strlen(name) + 1;
    if (bytes > SIZE_MAX - sizeof(ZyEntry)) {
        return ZY_CLASS_BAD_INPUT;
    }
    ZyGcObject *object = zy_heap_alloc(heap, sizeof(ZyEntry) + bytes, zy_trace_entry, NULL);
    if (!object) {
        return ZY_CLASS_OOM;
    }
    entry = zy_gc_data(object);
    entry->next = *head;
    entry->member = member;
    memcpy(entry->name, name, bytes);
    *head = object;
    return ZY_CLASS_OK;
}

ZyClassStatus zy_class_define(ZyClass *cls, const char *name, ZyMember member)
{
    if (!cls || !name || !*name) {
        return ZY_CLASS_BAD_INPUT;
    }
    switch (member.kind) {
    case ZY_MEMBER_VALUE:
        break;
    case ZY_MEMBER_BYTECODE: {
        if (member.value.tag != ZY_VALUE_OBJECT || !zy_valid_value(cls->heap, member.value))
            return ZY_CLASS_BAD_INPUT;
        const ZyObject *header = zy_gc_data(member.value.as.object);
        if (header->kind != ZY_OBJ_CALLABLE) return ZY_CLASS_BAD_INPUT;
        break;
    }
    case ZY_MEMBER_METHOD:
        if (!member.as.method) {
            return ZY_CLASS_BAD_INPUT;
        }
        break;
    case ZY_MEMBER_DESCRIPTOR:
    case ZY_MEMBER_PROPERTY:
        if (!member.as.descriptor.get ||
            (member.kind == ZY_MEMBER_DESCRIPTOR && member.as.descriptor.set)) {
            return ZY_CLASS_BAD_INPUT;
        }
        break;
    default:
        return ZY_CLASS_BAD_INPUT;
    }
    return zy_store_member(cls->heap, &cls->members, name, member);
}

ZyClassStatus zy_class_lookup(const ZyClass *cls, const char *name, ZyMember *out)
{
    if (!out) {
        return ZY_CLASS_BAD_INPUT;
    }
    *out = (ZyMember){0};
    if (!cls || !name || !*name) {
        return ZY_CLASS_BAD_INPUT;
    }
    const ZyMember *member = zy_find_member(cls, name);
    if (!member) {
        return ZY_CLASS_NO_ATTRIBUTE;
    }
    *out = *member;
    return ZY_CLASS_OK;
}

/* Keep a snapshot of the receiver, function and closure. A later change to
 * the class definition must leave previously saved methods callable. */
static ZyClassStatus zy_bind_method(ZyInstance *self, const ZyMember *member, ZyValue *out)
{
    ZyGcObject *object = zy_heap_alloc(self->cls->heap, sizeof(ZyBoundMethod),
                                      zy_trace_method, NULL);
    if (!object) {
        return ZY_CLASS_OOM;
    }
    ZyBoundMethod *bound = zy_gc_data(object);
    *bound = (ZyBoundMethod){.header = {ZY_OBJ_METHOD}, .receiver = self,
                             .method = member->kind == ZY_MEMBER_METHOD ? member->as.method : NULL,
                             .closure = member->value};
    *out = zy_from_object(object);
    return ZY_CLASS_OK;
}

static ZyClassStatus zy_finish_call(ZyHeap *heap, ZyClassStatus status,
                                    ZyValue result, ZyValue *out)
{
    if (status == ZY_CLASS_OK) {
        if (!zy_valid_value(heap, result)) {
            return ZY_CLASS_BAD_INPUT;
        }
        *out = result;
    }
    return status;
}

ZyClassStatus zy_instance_get(ZyInstance *self, const char *name, ZyValue *out)
{
    if (!self || !name || !*name || !out) {
        return ZY_CLASS_BAD_INPUT;
    }
    const ZyMember *member = zy_find_member(self->cls, name);
    if (!member || member->kind != ZY_MEMBER_PROPERTY) {
        const ZyEntry *field = zy_find_entry(self->fields, name);
        if (field) {
            *out = field->member.value;
            return ZY_CLASS_OK;
        }
    }
    if (!member) {
        return ZY_CLASS_NO_ATTRIBUTE;
    }
    if (member->kind == ZY_MEMBER_METHOD || member->kind == ZY_MEMBER_BYTECODE) {
        return zy_bind_method(self, member, out);
    }
    if (member->kind == ZY_MEMBER_VALUE) {
        *out = member->value;
        return ZY_CLASS_OK;
    }

    /* A callback can replace its own definition and run a collection. */
    ZyHeap *heap = self->cls->heap;
    ZyValue roots[] = {zy_instance_value(self), member->value};
    if (!zy_hold_values(heap, roots, 2)) {
        return ZY_CLASS_BAD_INPUT;
    }
    ZyValue result = zy_nil();
    ZyClassStatus status = member->as.descriptor.get(self, roots[1], &result);
    zy_release_values(heap, roots, 2);
    return zy_finish_call(heap, status, result, out);
}

ZyClassStatus zy_instance_set(ZyInstance *self, const char *name, ZyValue value)
{
    if (!self || !name || !*name) {
        return ZY_CLASS_BAD_INPUT;
    }
    const ZyMember *member = zy_find_member(self->cls, name);
    if (member && member->kind == ZY_MEMBER_PROPERTY) {
        if (!member->as.descriptor.set) {
            return ZY_CLASS_READ_ONLY;
        }
        ZyHeap *heap = self->cls->heap;
        ZyValue roots[] = {zy_instance_value(self), member->value, value};
        if (!zy_hold_values(heap, roots, 3)) {
            return ZY_CLASS_BAD_INPUT;
        }
        ZyClassStatus status = member->as.descriptor.set(self, roots[1], value);
        zy_release_values(heap, roots, 3);
        return status;
    }
    ZyMember field = {.kind = ZY_MEMBER_VALUE, .value = value};
    return zy_store_member(self->cls->heap, &self->fields, name, field);
}

/* The caller roots the receiver and closure. Release the argument roots
 * before publishing the result, since out may be one of the argument slots. */
static ZyClassStatus zy_invoke(ZyInstance *self, ZyMethod method, ZyValue closure,
                               const ZyValue *args, size_t argc, ZyValue *out)
{
    ZyHeap *heap = self->cls->heap;
    if (!zy_hold_values(heap, args, argc)) {
        return ZY_CLASS_BAD_INPUT;
    }
    ZyValue result = zy_nil();
    ZyClassStatus status = method(self, closure, args, argc, &result);
    zy_release_values(heap, args, argc);
    return zy_finish_call(heap, status, result, out);
}

ZyClassStatus zy_attribute_call(ZyValue attribute, const ZyValue *args,
                                size_t argc, ZyValue *out)
{
    if (!out || (argc && !args) || argc > SIZE_MAX / sizeof(*args)) {
        return ZY_CLASS_BAD_INPUT;
    }
    if (attribute.tag != ZY_VALUE_OBJECT) {
        return ZY_CLASS_NOT_CALLABLE;
    }
    if (!attribute.as.object) {
        return ZY_CLASS_BAD_INPUT;
    }
    const void *payload = zy_gc_data(attribute.as.object);
    const ZyObject *header = payload;
    if (header->kind != ZY_OBJ_METHOD) {
        return ZY_CLASS_NOT_CALLABLE;
    }
    const ZyBoundMethod *bound = payload;
    if (!bound->method) return ZY_CLASS_NOT_CALLABLE;
    ZyHeap *heap = bound->receiver->cls->heap;
    if (!zy_gc_retain(heap, attribute.as.object)) {
        return ZY_CLASS_BAD_INPUT;
    }
    ZyClassStatus status = zy_invoke(bound->receiver, bound->method, bound->closure,
                                    args, argc, out);
    zy_gc_release(heap, attribute.as.object);
    return status;
}

bool zy_bound_bytecode(ZyValue method, ZyValue *receiver, ZyValue *closure)
{
    if (method.tag != ZY_VALUE_OBJECT || !method.as.object) return false;
    const ZyObject *header = zy_gc_data(method.as.object);
    if (header->kind != ZY_OBJ_METHOD) return false;
    const ZyBoundMethod *bound = (const ZyBoundMethod *)header;
    if (bound->method) return false;
    if (receiver) *receiver = zy_instance_value(bound->receiver);
    if (closure) *closure = bound->closure;
    return true;
}

ZyClassStatus zy_instance_allocate(ZyClass *cls, ZyInstance **out)
{
    if (!out) return ZY_CLASS_BAD_INPUT;
    *out = NULL;
    if (!cls) return ZY_CLASS_BAD_INPUT;
    ZyGcObject *object = zy_heap_alloc(cls->heap, sizeof(ZyInstance), zy_trace_instance, NULL);
    if (!object) return ZY_CLASS_OOM;
    ZyInstance *self = zy_gc_data(object);
    *self = (ZyInstance){.header = {ZY_OBJ_INSTANCE}, .object = object, .cls = cls};
    *out = self;
    return ZY_CLASS_OK;
}

ZyClassStatus zy_instance_new(ZyClass *cls, const ZyValue *args, size_t argc,
                              ZyInstance **out)
{
    if (!out) {
        return ZY_CLASS_BAD_INPUT;
    }
    *out = NULL;
    if (!cls || (argc && !args) || argc > SIZE_MAX / sizeof(*args)) {
        return ZY_CLASS_BAD_INPUT;
    }
    const ZyMember *init = zy_find_member(cls, "init");
    if (init && init->kind != ZY_MEMBER_METHOD) {
        return ZY_CLASS_NOT_CALLABLE;
    }
    if (!init && argc) {
        return ZY_CLASS_BAD_ARITY;
    }
    ZyInstance *self;
    ZyClassStatus allocated = zy_instance_allocate(cls, &self);
    if (allocated != ZY_CLASS_OK) return allocated;
    if (init) {
        /* Direct init needs no separately allocated bound method. */
        ZyValue roots[] = {zy_instance_value(self), init->value};
        if (!zy_hold_values(cls->heap, roots, 2)) {
            return ZY_CLASS_BAD_INPUT;
        }
        ZyValue ignored;
        ZyClassStatus status = zy_invoke(self, init->as.method, roots[1], args, argc, &ignored);
        zy_release_values(cls->heap, roots, 2);
        if (status != ZY_CLASS_OK) {
            return status;
        }
    }
    *out = self;
    return ZY_CLASS_OK;
}
