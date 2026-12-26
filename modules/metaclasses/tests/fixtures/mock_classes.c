#include "classes.h"
#include <string.h>

/* Minimal test double for adapter behavior. No real class layout or GC. */
struct ZyClass {
    ZyObject header;
    ZyHeap *heap;
    ZyGcObject *object;
    ZyClass *base;
    ZyClass *metaclass;
    bool metaclass_bound;
    char name[64];
    size_t count;
    struct { char name[64]; ZyMember member; } entries[8];
};

ZyClassStatus zy_class_new(ZyHeap *heap, const char *name, ZyClass *const *bases,
                           size_t count, ZyClass **out)
{
    if (out == NULL) return ZY_CLASS_BAD_INPUT;
    *out = NULL;
    if (heap == NULL || name == NULL || !*name || strlen(name) >= 64 ||
        count > 1 || (count && (bases == NULL || bases[0] == NULL ||
        bases[0]->heap != heap))) return ZY_CLASS_BAD_INPUT;
    ZyGcObject *object = zy_heap_alloc(heap, sizeof(ZyClass), NULL, NULL);
    if (object == NULL) return ZY_CLASS_OOM;
    ZyClass *cls = zy_gc_data(object);
    cls->header.kind = ZY_OBJ_CLASS;
    cls->heap = heap;
    cls->object = object;
    cls->base = count ? bases[0] : NULL;
    cls->metaclass = cls->base ? cls->base->metaclass : NULL;
    strcpy(cls->name, name);
    *out = cls;
    return ZY_CLASS_OK;
}
ZyValue zy_class_value(const ZyClass *cls) { return cls ? zy_from_object(cls->object) : zy_nil(); }
ZyGcObject *zy_class_object(const ZyClass *cls) { return cls ? cls->object : NULL; }
const char *zy_class_name(const ZyClass *cls) { return cls ? cls->name : NULL; }
size_t zy_class_mro_size(const ZyClass *cls) {
    return cls ? 1 + zy_class_mro_size(cls->base) : 0;
}
const ZyClass *zy_class_mro_at(const ZyClass *cls, size_t index) {
    return cls == NULL || index == 0 ? cls : zy_class_mro_at(cls->base, index - 1);
}

ZyClass *zy_class_metaclass(const ZyClass *cls) { return cls ? cls->metaclass : NULL; }
ZyClassStatus zy_class_set_metaclass(ZyClass *cls, ZyClass *meta)
{
    if (!cls || cls == meta || (meta && meta->heap != cls->heap)) return ZY_CLASS_BAD_INPUT;
    if (cls->metaclass_bound) return cls->metaclass == meta ? ZY_CLASS_OK : ZY_CLASS_READ_ONLY;
    if (cls->metaclass) {
        ZyClass *p = meta;
        while (p && p != cls->metaclass) p = p->base;
        if (!p) return ZY_CLASS_BAD_INPUT;
    }
    cls->metaclass = meta;
    cls->metaclass_bound = true;
    return ZY_CLASS_OK;
}

ZyClassStatus zy_class_define(ZyClass *cls, const char *name, ZyMember member)
{
    if (cls == NULL || name == NULL || strlen(name) >= 64 || !*name ||
        member.kind < ZY_MEMBER_VALUE || member.kind > ZY_MEMBER_PROPERTY ||
        (member.kind == ZY_MEMBER_METHOD && member.as.method == NULL) ||
        ((member.kind == ZY_MEMBER_PROPERTY || member.kind == ZY_MEMBER_DESCRIPTOR) &&
         member.as.descriptor.get == NULL)) return ZY_CLASS_BAD_INPUT;
    size_t i;
    for (i = 0; i < cls->count; ++i) {
        if (strcmp(cls->entries[i].name, name) == 0) break;
    }
    if (i == sizeof(cls->entries)/sizeof(cls->entries[0])) return ZY_CLASS_OOM;
    if (i == cls->count) ++cls->count;
    strcpy(cls->entries[i].name, name);
    cls->entries[i].member = member;
    return ZY_CLASS_OK;
}

ZyClassStatus zy_class_lookup(const ZyClass *cls, const char *name, ZyMember *out)
{
    if (out == NULL || cls == NULL || name == NULL) return ZY_CLASS_BAD_INPUT;
    for (size_t i = 0; i < cls->count; ++i) {
        if (strcmp(cls->entries[i].name, name) == 0) {
            *out = cls->entries[i].member;
            return ZY_CLASS_OK;
        }
    }
    return cls->base ? zy_class_lookup(cls->base, name, out) : ZY_CLASS_NO_ATTRIBUTE;
}
