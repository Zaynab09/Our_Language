#include "classes.h"

#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static ZyClass *zy_new_class(ZyHeap *heap, const char *name, ZyClass *base)
{
    ZyClass *cls = NULL;
    assert(zy_class_new(heap, name, base ? &base : NULL, base ? 1u : 0u, &cls) == ZY_CLASS_OK);
    assert(cls && strcmp(zy_class_name(cls), name) == 0);
    return cls;
}

static ZyClass *zy_derive(ZyHeap *heap, const char *name, ZyClass *left, ZyClass *right)
{
    ZyClass *bases[] = {left, right};
    ZyClass *cls = NULL;
    assert(zy_class_new(heap, name, bases, 2, &cls) == ZY_CLASS_OK);
    return cls;
}

static ZyInstance *zy_empty_instance(ZyClass *cls)
{
    ZyInstance *self = NULL;
    assert(zy_instance_new(cls, NULL, 0, &self) == ZY_CLASS_OK);
    assert(zy_instance_class(self) == cls);
    return self;
}

static ZyGcObject *zy_text(ZyHeap *heap, const char *text)
{
    size_t bytes = strlen(text) + 1;
    ZyGcObject *box = zy_heap_alloc(heap, bytes, NULL, NULL);
    assert(box);
    memcpy(zy_gc_data(box), text, bytes);
    return box;
}

static ZyAttribute zy_get(ZyInstance *self, const char *name)
{
    ZyAttribute attr;
    assert(zy_instance_get(self, name, &attr) == ZY_CLASS_OK);
    return attr;
}

static void zy_collect_all(ZyHeap *heap)
{
    size_t expected = zy_heap_count(heap), reclaimed = 0;
    assert(zy_gc_collect(heap, &reclaimed));
    assert(reclaimed == expected && zy_heap_count(heap) == 0);
    zy_heap_destroy(heap);
}

/* Native callbacks stand in for compiled method bodies from section 11. */
static ZyClassStatus zy_init_user(ZyInstance *self, ZyGcObject *closure,
                                  ZyGcObject *const *args, size_t argc, ZyGcObject **out)
{
    (void)closure;
    (void)out;
    if (argc != 1) {
        return ZY_CLASS_BAD_ARITY;
    }
    return zy_instance_set(self, "name", args[0]);
}

static ZyClassStatus zy_greet(ZyInstance *self, ZyGcObject *closure,
                              ZyGcObject *const *args, size_t argc, ZyGcObject **out)
{
    (void)args;
    if (argc != 0) {
        return ZY_CLASS_BAD_ARITY;
    }
    ZyHeap *heap = *(ZyHeap **)zy_gc_data(closure);
    ZyAttribute name = zy_get(self, "name");
    char text[64];
    int length = snprintf(text, sizeof(text), "Hello %s", (char *)zy_gc_data(name.value));
    assert(length > 0 && (size_t)length < sizeof(text));
    *out = zy_text(heap, text);
    return ZY_CLASS_OK;
}

static void zy_test_users(void)
{
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    ZyClass *user = zy_new_class(heap, "User", NULL);
    ZyGcObject *context = zy_heap_alloc(heap, sizeof(heap), NULL, NULL);
    assert(context);
    *(ZyHeap **)zy_gc_data(context) = heap;
    ZyMember init = {.kind = ZY_MEMBER_METHOD, .as.method = zy_init_user};
    ZyMember greet = {.kind = ZY_MEMBER_METHOD, .value = context, .as.method = zy_greet};
    assert(zy_class_define(user, "init", init) == ZY_CLASS_OK);
    assert(zy_class_define(user, "greet", greet) == ZY_CLASS_OK);
    ZyClass *student = zy_new_class(heap, "Student", user);
    ZyGcObject *ali = zy_text(heap, "Ali"), *mina = zy_text(heap, "Mina");
    ZyInstance *first = NULL, *second = NULL;
    assert(zy_instance_new(user, &ali, 1, &first) == ZY_CLASS_OK);
    assert(zy_instance_new(student, &mina, 1, &second) == ZY_CLASS_OK);
    assert(zy_get(first, "name").value == ali && zy_get(second, "name").value == mina);
    ZyAttribute method = zy_get(first, "greet");
    assert(method.receiver == first && method.method == zy_greet);
    ZyGcObject *result = NULL;
    assert(zy_attribute_call(&method, NULL, 0, &result) == ZY_CLASS_OK);
    assert(strcmp(zy_gc_data(result), "Hello Ali") == 0);
    method = zy_get(second, "greet");
    assert(method.receiver == second);
    assert(zy_attribute_call(&method, NULL, 0, &result) == ZY_CLASS_OK);
    assert(strcmp(zy_gc_data(result), "Hello Mina") == 0);
    assert(zy_attribute_call(&method, &ali, 1, &result) == ZY_CLASS_BAD_ARITY && !result);
    ZyInstance *bad = first;
    assert(zy_instance_new(student, NULL, 0, &bad) == ZY_CLASS_BAD_ARITY && !bad);

    char field[] = "score";
    assert(zy_instance_set(first, field, NULL) == ZY_CLASS_OK);
    field[0] = 'X';
    assert(!zy_get(first, "score").value);
    ZyAttribute missing = method;
    assert(zy_instance_get(second, "score", &missing) == ZY_CLASS_NO_ATTRIBUTE);
    assert(!missing.value && !missing.method && !missing.receiver);
    assert(zy_instance_set(first, "greet", ali) == ZY_CLASS_OK);
    ZyAttribute plain = zy_get(first, "greet");
    assert(plain.value == ali && !plain.method);
    assert(zy_attribute_call(&plain, NULL, 0, &result) == ZY_CLASS_NOT_CALLABLE && !result);
    assert(zy_get(second, "greet").method == zy_greet);
    zy_collect_all(heap);
}

static ZyClassStatus zy_speak(ZyInstance *self, ZyGcObject *closure,
                              ZyGcObject *const *args, size_t argc, ZyGcObject **out)
{
    (void)args;
    assert(self && argc == 0);
    *out = closure;
    return ZY_CLASS_OK;
}

static void zy_test_c3(void)
{
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    char name[] = "Animal";
    ZyClass *animal = zy_new_class(heap, name, NULL);
    name[0] = 'X';
    assert(strcmp(zy_class_name(animal), "Animal") == 0);
    ZyClass *left = zy_new_class(heap, "Left", animal);
    ZyClass *right = zy_new_class(heap, "Right", animal);
    ZyClass *dog = zy_derive(heap, "Dog", left, right);
    const ZyClass *order[] = {dog, left, right, animal};
    assert(zy_class_mro_size(dog) == 4);
    for (size_t i = 0; i < 4; ++i) {
        assert(zy_class_mro_at(dog, i) == order[i]);
    }
    assert(!zy_class_mro_at(dog, 4));
    ZyInstance *pet = zy_empty_instance(dog);
    ZyMember voice = {.kind = ZY_MEMBER_METHOD, .value = zy_text(heap, "Animal"),
                      .as.method = zy_speak};
    assert(zy_class_define(animal, "speak", voice) == ZY_CLASS_OK);
    assert(zy_get(pet, "speak").value == voice.value);
    voice.value = zy_text(heap, "Right");
    assert(zy_class_define(right, "speak", voice) == ZY_CLASS_OK);
    ZyAttribute inherited = zy_get(pet, "speak");
    assert(inherited.value == voice.value && inherited.receiver == pet);
    voice.value = zy_text(heap, "Dog");
    assert(zy_class_define(dog, "speak", voice) == ZY_CLASS_OK);
    ZyAttribute override = zy_get(pet, "speak");
    ZyGcObject *sound = NULL;
    assert(zy_attribute_call(&override, NULL, 0, &sound) == ZY_CLASS_OK);
    assert(strcmp(zy_gc_data(sound), "Dog") == 0);
    assert(zy_attribute_call(&inherited, NULL, 0, &sound) == ZY_CLASS_OK);
    assert(strcmp(zy_gc_data(sound), "Right") == 0);

    ZyClass *reverse = zy_derive(heap, "Reverse", right, left);
    size_t before = zy_heap_count(heap);
    ZyClass *conflict = dog;
    ZyClass *bad[] = {dog, reverse};
    assert(zy_class_new(heap, "Conflict", bad, 2, &conflict) == ZY_CLASS_INCONSISTENT_MRO);
    assert(!conflict);
    bad[0] = animal;
    bad[1] = dog;
    assert(zy_class_new(heap, "Conflict", bad, 2, &conflict) == ZY_CLASS_INCONSISTENT_MRO);
    bad[1] = animal;
    assert(zy_class_new(heap, "Twice", bad, 2, &conflict) == ZY_CLASS_DUPLICATE_BASE);
    assert(!conflict && zy_heap_count(heap) == before);
    zy_collect_all(heap);
}

static ZyClassStatus zy_get_default(ZyInstance *self, ZyGcObject *closure, ZyGcObject **out)
{
    (void)self;
    *out = closure;
    return ZY_CLASS_OK;
}

static ZyClassStatus zy_get_backing(ZyInstance *self, ZyGcObject *closure, ZyGcObject **out)
{
    ZyAttribute field;
    ZyClassStatus status = zy_instance_get(self, "_name", &field);
    *out = status == ZY_CLASS_OK ? field.value : closure;
    return status;
}

static ZyClassStatus zy_set_backing(ZyInstance *self, ZyGcObject *closure, ZyGcObject *value)
{
    (void)closure;
    return value ? zy_instance_set(self, "_name", value) : ZY_CLASS_BAD_INPUT;
}

static void zy_test_descriptors(void)
{
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    ZyClass *base = zy_new_class(heap, "Base", NULL);
    ZyClass *child = zy_new_class(heap, "Child", base);
    ZyInstance *self = zy_empty_instance(child);
    ZyGcObject *fallback = zy_text(heap, "fallback");
    ZyGcObject *local = zy_text(heap, "own");
    ZyMember member = {.kind = ZY_MEMBER_DESCRIPTOR, .value = fallback,
                       .as.descriptor = {zy_get_default, NULL}};
    assert(zy_class_define(base, "name", member) == ZY_CLASS_OK);
    assert(zy_get(self, "name").value == fallback);
    assert(zy_instance_set(self, "name", local) == ZY_CLASS_OK);
    assert(zy_get(self, "name").value == local);

    member.kind = ZY_MEMBER_PROPERTY;
    assert(zy_class_define(base, "name", member) == ZY_CLASS_OK);
    assert(zy_get(self, "name").value == fallback);
    assert(zy_instance_set(self, "name", local) == ZY_CLASS_READ_ONLY);
    member.as.descriptor.get = zy_get_backing;
    member.as.descriptor.set = zy_set_backing;
    assert(zy_class_define(base, "name", member) == ZY_CLASS_OK);
    ZyMember raw;
    assert(zy_class_lookup(child, "name", &raw) == ZY_CLASS_OK);
    assert(raw.kind == ZY_MEMBER_PROPERTY && raw.as.descriptor.get == zy_get_backing);
    ZyAttribute attr = {.value = local};
    assert(zy_instance_get(self, "name", &attr) == ZY_CLASS_NO_ATTRIBUTE && !attr.value);
    ZyGcObject *updated = zy_text(heap, "updated");
    assert(zy_instance_set(self, "name", updated) == ZY_CLASS_OK);
    assert(zy_get(self, "name").value == updated && zy_get(self, "_name").value == updated);
    assert(zy_instance_set(self, "name", NULL) == ZY_CLASS_BAD_INPUT);
    assert(zy_get(self, "name").value == updated);

    /* A subclass's ordinary definition hides even a base property. */
    ZyMember plain = {.kind = ZY_MEMBER_VALUE, .value = fallback};
    assert(zy_class_define(child, "name", plain) == ZY_CLASS_OK);
    assert(zy_get(self, "name").value == local);
    ZyInstance *fresh = zy_empty_instance(child);
    assert(zy_get(fresh, "name").value == fallback);
    assert(zy_instance_set(fresh, "name", updated) == ZY_CLASS_OK);
    assert(zy_get(fresh, "name").value == updated);
    assert(zy_get(self, "name").value == local);
    zy_collect_all(heap);
}

static ZyClassStatus zy_replace_during_call(ZyInstance *self, ZyGcObject *closure,
                                            ZyGcObject *const *args, size_t argc,
                                            ZyGcObject **out)
{
    (void)args;
    (void)argc;
    ZyHeap *heap = *(ZyHeap **)zy_gc_data(closure);
    ZyMember replacement = {.kind = ZY_MEMBER_VALUE};
    assert(zy_class_define(zy_instance_class(self), "run", replacement) == ZY_CLASS_OK);
    assert(zy_gc_collect(heap, NULL));
    assert(*(ZyHeap **)zy_gc_data(closure) == heap);
    assert(zy_get(self, "cycle").value == zy_instance_object(self));
    *out = closure;
    return ZY_CLASS_OK;
}

static ZyClassStatus zy_collect_on_set(ZyInstance *self, ZyGcObject *closure, ZyGcObject *value)
{
    ZyHeap *heap = *(ZyHeap **)zy_gc_data(closure);
    assert(zy_gc_collect(heap, NULL));
    assert(strcmp(zy_gc_data(value), "live") == 0);
    return zy_instance_set(self, "_data", value);
}

static void zy_test_gc(void)
{
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    ZyClass *base = zy_new_class(heap, "Base", NULL);
    ZyClass *derived = zy_new_class(heap, "Derived", base);
    ZyInstance *self = zy_empty_instance(derived);
    ZyGcObject *closure = zy_heap_alloc(heap, sizeof(heap), NULL, NULL);
    assert(closure);
    *(ZyHeap **)zy_gc_data(closure) = heap;
    ZyMember method = {.kind = ZY_MEMBER_METHOD, .value = closure,
                       .as.method = zy_replace_during_call};
    assert(zy_class_define(derived, "run", method) == ZY_CLASS_OK);
    assert(zy_instance_set(self, "cycle", zy_instance_object(self)) == ZY_CLASS_OK);
    ZyAttribute bound = zy_get(self, "run");
    ZyGcObject *result = NULL;
    assert(zy_attribute_call(&bound, NULL, 0, &result) == ZY_CLASS_OK && result == closure);
    assert(zy_gc_external_refcount(closure) == 0);
    assert(zy_gc_external_refcount(zy_instance_object(self)) == 0);

    /* A saved bound method keeps both its receiver and replaced closure. */
    assert(zy_gc_add_source(heap, &bound, zy_attribute_trace));
    size_t reclaimed = SIZE_MAX;
    assert(zy_gc_collect(heap, &reclaimed) && reclaimed == 0);
    assert(strcmp(zy_class_name(zy_class_mro_at(zy_instance_class(self), 1)), "Base") == 0);
    result = NULL;
    assert(zy_attribute_call(&bound, NULL, 0, &result) == ZY_CLASS_OK && result == closure);
    assert(zy_gc_remove_root(heap, &bound));
    ZyMember property = {.kind = ZY_MEMBER_PROPERTY, .value = closure,
                         .as.descriptor = {zy_get_default, zy_collect_on_set}};
    assert(zy_class_define(base, "data", property) == ZY_CLASS_OK);
    assert(zy_instance_set(self, "data", zy_text(heap, "live")) == ZY_CLASS_OK);
    ZyGcObject *root = zy_instance_object(self);
    assert(zy_gc_add_root(heap, &root));
    assert(zy_gc_collect(heap, &reclaimed) && reclaimed == 0);
    assert(strcmp(zy_gc_data(zy_get(self, "_data").value), "live") == 0);
    assert(zy_gc_remove_root(heap, &root));
    zy_collect_all(heap);
}

static void zy_test_bad_input(void)
{
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    ZyHeap *other = zy_heap_create(zy_default_allocator());
    ZyClass *base = zy_new_class(heap, "Base", NULL);
    ZyClass *foreign = zy_new_class(other, "Foreign", NULL);
    ZyInstance *self = zy_empty_instance(base);
    ZyClass *out = base, *absent = NULL;
    assert(zy_class_new(heap, "Bad", NULL, 0, NULL) == ZY_CLASS_BAD_INPUT);
    assert(zy_class_new(NULL, "Bad", NULL, 0, &out) == ZY_CLASS_BAD_INPUT && !out);
    assert(zy_class_new(heap, "", NULL, 0, &out) == ZY_CLASS_BAD_INPUT);
    assert(zy_class_new(heap, NULL, NULL, 0, &out) == ZY_CLASS_BAD_INPUT);
    assert(zy_class_new(heap, "Bad", NULL, 1, &out) == ZY_CLASS_BAD_INPUT);
    assert(zy_class_new(heap, "Bad", &base, SIZE_MAX, &out) == ZY_CLASS_BAD_INPUT);
    assert(zy_class_new(heap, "Bad", &absent, 1, &out) == ZY_CLASS_BAD_INPUT);
    assert(zy_class_new(heap, "Bad", &foreign, 1, &out) == ZY_CLASS_BAD_INPUT);
    assert(!zy_class_object(NULL) && !zy_class_name(NULL) && !zy_class_mro_size(NULL));
    assert(!zy_instance_class(NULL) && !zy_instance_object(NULL));
    ZyMember bad[] = {
        {.kind = (ZyMemberKind)99},
        {.kind = ZY_MEMBER_METHOD},
        {.kind = ZY_MEMBER_PROPERTY},
        {.kind = ZY_MEMBER_DESCRIPTOR, .as.descriptor = {zy_get_default, zy_set_backing}},
        {.kind = ZY_MEMBER_VALUE, .value = zy_class_object(foreign)}
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        assert(zy_class_define(base, "bad", bad[i]) == ZY_CLASS_BAD_INPUT);
    }
    ZyMember raw = {0};
    assert(zy_class_define(NULL, "bad", raw) == ZY_CLASS_BAD_INPUT);
    assert(zy_class_define(base, "", raw) == ZY_CLASS_BAD_INPUT);
    assert(zy_class_lookup(base, "bad", &raw) == ZY_CLASS_NO_ATTRIBUTE);
    assert(zy_class_lookup(base, "bad", NULL) == ZY_CLASS_BAD_INPUT);
    assert(zy_class_lookup(NULL, "bad", &raw) == ZY_CLASS_BAD_INPUT);
    assert(zy_instance_set(self, "x", zy_class_object(foreign)) == ZY_CLASS_BAD_INPUT);
    assert(zy_instance_set(self, NULL, NULL) == ZY_CLASS_BAD_INPUT);
    assert(zy_instance_set(NULL, "x", NULL) == ZY_CLASS_BAD_INPUT);
    ZyAttribute attr;
    assert(zy_instance_get(self, "x", &attr) == ZY_CLASS_NO_ATTRIBUTE);
    assert(zy_instance_get(self, "x", NULL) == ZY_CLASS_BAD_INPUT);
    assert(zy_instance_get(NULL, "x", &attr) == ZY_CLASS_BAD_INPUT);
    ZyMember property = {.kind = ZY_MEMBER_PROPERTY,
                         .as.descriptor = {zy_get_backing, zy_set_backing}};
    assert(zy_class_define(base, "p", property) == ZY_CLASS_OK);
    assert(zy_instance_set(self, "p", zy_class_object(foreign)) == ZY_CLASS_BAD_INPUT);
    ZyGcObject *value = zy_class_object(base);
    ZyInstance *bad_instance = self;
    assert(zy_instance_new(base, NULL, 0, NULL) == ZY_CLASS_BAD_INPUT);
    assert(zy_instance_new(NULL, NULL, 0, &bad_instance) == ZY_CLASS_BAD_INPUT && !bad_instance);
    assert(zy_instance_new(base, NULL, 1, &bad_instance) == ZY_CLASS_BAD_INPUT);
    assert(zy_instance_new(base, &value, 1, &bad_instance) == ZY_CLASS_BAD_ARITY);
    assert(zy_class_define(base, "init", raw) == ZY_CLASS_OK);
    assert(zy_instance_new(base, NULL, 0, &bad_instance) == ZY_CLASS_NOT_CALLABLE);
    assert(zy_attribute_call(NULL, NULL, 0, &value) == ZY_CLASS_BAD_INPUT && !value);
    ZyAttribute forged = {.method = zy_speak};
    assert(zy_attribute_call(&forged, NULL, 0, &value) == ZY_CLASS_BAD_INPUT && !value);
    forged.receiver = self;
    forged.value = zy_class_object(foreign);
    assert(zy_attribute_call(&forged, NULL, 0, &value) == ZY_CLASS_BAD_INPUT);
    assert(zy_attribute_call(&forged, NULL, 1, &value) == ZY_CLASS_BAD_INPUT);
    assert(zy_attribute_call(&forged, NULL, 0, NULL) == ZY_CLASS_BAD_INPUT);
    zy_collect_all(other);
    zy_collect_all(heap);
}

typedef struct {
    size_t live, remaining;
} ZyStorage;

static void *zy_test_alloc(void *context, size_t bytes)
{
    ZyStorage *storage = context;
    if (!storage->remaining) {
        return NULL;
    }
    --storage->remaining;
    void *p = malloc(bytes);
    assert(p);
    ++storage->live;
    return p;
}

static void zy_test_free(void *context, void *p)
{
    ZyStorage *storage = context;
    assert(storage->live && p);
    --storage->live;
    free(p);
}

static void zy_test_oom(void)
{
    ZyStorage storage = {.remaining = 10};
    ZyHeap *heap = zy_heap_create((ZyAllocator){&storage, zy_test_alloc, zy_test_free});
    ZyClass *a = zy_new_class(heap, "A", NULL);
    ZyClass *b = zy_new_class(heap, "B", NULL);
    ZyClass *bases[] = {a, b};
    ZyInstance *existing = zy_empty_instance(a);
    ZyGcObject *arg = zy_text(heap, "unchanged");
    assert(zy_instance_set(existing, "field", arg) == ZY_CLASS_OK);
    storage.remaining = 0;
    size_t before = zy_heap_count(heap);
    ZyClass *cls = b;
    assert(zy_class_new(heap, "C", bases, 2, &cls) == ZY_CLASS_OOM && !cls);
    ZyInstance *self = existing;
    assert(zy_instance_new(b, NULL, 0, &self) == ZY_CLASS_OOM && !self);
    ZyMember init = {.kind = ZY_MEMBER_METHOD, .as.method = zy_init_user};
    assert(zy_class_define(a, "init", init) == ZY_CLASS_OOM);
    assert(zy_instance_set(existing, "new", arg) == ZY_CLASS_OOM);
    assert(zy_get(existing, "field").value == arg && zy_heap_count(heap) == before);
    assert(zy_instance_set(existing, "field", NULL) == ZY_CLASS_OK);
    storage.remaining = 2;
    assert(zy_class_define(a, "init", init) == ZY_CLASS_OK);
    /* Instance allocation succeeds, then the field write in init fails. */
    assert(zy_instance_new(a, &arg, 1, &self) == ZY_CLASS_OOM && !self);
    zy_collect_all(heap);
    assert(storage.live == 0);
}

int main(void)
{
    zy_test_users();
    zy_test_c3();
    zy_test_descriptors();
    zy_test_gc();
    zy_test_bad_input();
    zy_test_oom();
    puts("OK: classes, instances, this, init, C3, descriptors, GC, invalid input, OOM");
    return 0;
}
