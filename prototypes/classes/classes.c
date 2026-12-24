#include "classes.h"

#include <stdint.h>
#include <string.h>

struct ZyClass {
    ZyHeap *heap;
    ZyGcObject *object, *members;
    const char *name;
    size_t count;
    ZyClass *order[];  /* self first, then the merged ancestors */
};

struct ZyInstance {
    ZyGcObject *object, *fields;
    ZyClass *cls;
};

typedef struct {
    ZyGcObject *next;
    ZyMember member;
    char name[];
} ZyEntry;

static void zy_trace_entry(const void *data, ZyVisit visit, void *context)
{
    const ZyEntry *entry = data;
    visit(entry->next, context);
    visit(entry->member.value, context);
}

static void zy_trace_class(const void *data, ZyVisit visit, void *context)
{
    const ZyClass *cls = data;
    visit(cls->members, context);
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

void zy_attribute_trace(const void *data, ZyVisit visit, void *context)
{
    const ZyAttribute *attr = data;
    visit(attr->value, context);
    if (attr->receiver) {
        visit(attr->receiver->object, context);
    }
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
                                    ZyClass *const *ancestors, size_t count, ZyClass **out)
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
    *cls = (ZyClass){.heap = heap, .object = object, .name = copy, .count = count + 1};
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
        return zy_store_class(heap, name, count ? bases[0]->order : NULL, capacity, out);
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
            status = zy_store_class(heap, name, merged, length, out);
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

static ZyClassStatus zy_store_member(ZyHeap *heap, ZyGcObject **head,
                                     const char *name, ZyMember member)
{
    /* Validate ownership through the public GC API, without retaining a
     * permanent root. Fields, including cycles, are ordinary traced edges. */
    if (member.value) {
        if (!zy_gc_retain(heap, member.value)) {
            return ZY_CLASS_BAD_INPUT;
        }
        zy_gc_release(heap, member.value);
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

/* Callbacks may replace the very member being invoked and run a collection.
 * Protect the receiver and its original closure for the whole call. */
static bool zy_hold_call(ZyInstance *self, ZyGcObject *closure)
{
    ZyHeap *heap = self->cls->heap;
    if (!zy_gc_retain(heap, self->object)) {
        return false;
    }
    if (closure && !zy_gc_retain(heap, closure)) {
        zy_gc_release(heap, self->object);
        return false;
    }
    return true;
}

static void zy_release_call(ZyInstance *self, ZyGcObject *closure)
{
    ZyHeap *heap = self->cls->heap;
    if (closure) {
        zy_gc_release(heap, closure);
    }
    zy_gc_release(heap, self->object);
}

ZyClassStatus zy_instance_get(ZyInstance *self, const char *name, ZyAttribute *out)
{
    if (!out) {
        return ZY_CLASS_BAD_INPUT;
    }
    *out = (ZyAttribute){0};
    if (!self || !name || !*name) {
        return ZY_CLASS_BAD_INPUT;
    }
    const ZyMember *member = zy_find_member(self->cls, name);
    if (!member || member->kind != ZY_MEMBER_PROPERTY) {
        const ZyEntry *field = zy_find_entry(self->fields, name);
        if (field) {
            out->value = field->member.value;
            return ZY_CLASS_OK;
        }
    }
    if (!member) {
        return ZY_CLASS_NO_ATTRIBUTE;
    }
    if (member->kind == ZY_MEMBER_METHOD) {
        *out = (ZyAttribute){member->value, member->as.method, self};
        return ZY_CLASS_OK;
    }
    if (member->kind == ZY_MEMBER_VALUE) {
        out->value = member->value;
        return ZY_CLASS_OK;
    }

    ZyGcObject *closure = member->value;
    if (!zy_hold_call(self, closure)) {
        return ZY_CLASS_BAD_INPUT;
    }
    ZyGcObject *result = NULL;
    ZyClassStatus status = member->as.descriptor.get(self, closure, &result);
    zy_release_call(self, closure);
    if (status == ZY_CLASS_OK) {
        out->value = result;
    }
    return status;
}

ZyClassStatus zy_instance_set(ZyInstance *self, const char *name, ZyGcObject *value)
{
    if (!self || !name || !*name) {
        return ZY_CLASS_BAD_INPUT;
    }
    const ZyMember *member = zy_find_member(self->cls, name);
    if (member && member->kind == ZY_MEMBER_PROPERTY) {
        if (!member->as.descriptor.set) {
            return ZY_CLASS_READ_ONLY;
        }
        ZyGcObject *closure = member->value;
        if (!zy_hold_call(self, closure)) {
            return ZY_CLASS_BAD_INPUT;
        }
        ZyHeap *heap = self->cls->heap;
        if (value && !zy_gc_retain(heap, value)) {
            zy_release_call(self, closure);
            return ZY_CLASS_BAD_INPUT;
        }
        ZyClassStatus status = member->as.descriptor.set(self, closure, value);
        if (value) {
            zy_gc_release(heap, value);
        }
        zy_release_call(self, closure);
        return status;
    }
    ZyMember field = {.kind = ZY_MEMBER_VALUE, .value = value};
    return zy_store_member(self->cls->heap, &self->fields, name, field);
}

ZyClassStatus zy_attribute_call(const ZyAttribute *attribute, ZyGcObject *const *args,
                                size_t argc, ZyGcObject **out)
{
    if (!out) {
        return ZY_CLASS_BAD_INPUT;
    }
    if (!attribute || (argc && !args)) {
        *out = NULL;
        return ZY_CLASS_BAD_INPUT;
    }
    ZyAttribute bound = *attribute;
    if (!bound.method) {
        *out = NULL;
        return ZY_CLASS_NOT_CALLABLE;
    }
    if (!bound.receiver || !zy_hold_call(bound.receiver, bound.value)) {
        *out = NULL;
        return ZY_CLASS_BAD_INPUT;
    }
    ZyGcObject *result = NULL;
    ZyClassStatus status = bound.method(bound.receiver, bound.value, args, argc, &result);
    zy_release_call(bound.receiver, bound.value);
    *out = status == ZY_CLASS_OK ? result : NULL;
    return status;
}

ZyClassStatus zy_instance_new(ZyClass *cls, ZyGcObject *const *args, size_t argc,
                              ZyInstance **out)
{
    if (!out) {
        return ZY_CLASS_BAD_INPUT;
    }
    *out = NULL;
    if (!cls || (argc && !args)) {
        return ZY_CLASS_BAD_INPUT;
    }
    const ZyMember *init = zy_find_member(cls, "init");
    if (init && init->kind != ZY_MEMBER_METHOD) {
        return ZY_CLASS_NOT_CALLABLE;
    }
    if (!init && argc) {
        return ZY_CLASS_BAD_ARITY;
    }
    ZyGcObject *object = zy_heap_alloc(cls->heap, sizeof(ZyInstance), zy_trace_instance, NULL);
    if (!object) {
        return ZY_CLASS_OOM;
    }
    ZyInstance *self = zy_gc_data(object);
    *self = (ZyInstance){.object = object, .cls = cls};
    if (init) {
        ZyAttribute bound = {init->value, init->as.method, self};
        ZyGcObject *ignored = NULL;
        ZyClassStatus status = zy_attribute_call(&bound, args, argc, &ignored);
        if (status != ZY_CLASS_OK) {
            return status;
        }
    }
    *out = self;
    return ZY_CLASS_OK;
}
