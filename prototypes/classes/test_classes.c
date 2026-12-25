#include "classes.h"
#include "zyron/text.h"

#ifdef ZY_CLASSES_WITH_VALUE
#include "zyron/type.h"
#endif
#ifdef ZY_CLASSES_WITH_ADAPTER
#include "zyron/umed_adapter.h"
#endif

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

static const void *zy_payload(ZyValue value, ZyObjectKind kind)
{
    assert(value.tag == ZY_VALUE_OBJECT && value.as.object);
    const ZyObject *header = zy_gc_data(value.as.object);
    assert(header->kind == kind);
#ifdef ZY_CLASSES_WITH_VALUE
    assert(zy_object_kind(value) == kind);
    if (kind == ZY_OBJ_CLASS || kind == ZY_OBJ_METHOD) {
        assert(zy_value_type(value) == ZY_TYPE_CALLABLE);
    } else if (kind == ZY_OBJ_INSTANCE) {
        assert(zy_value_type(value) == ZY_TYPE_INSTANCE);
    }
#endif
    return header;
}

static bool zy_same_object(ZyValue a, ZyValue b)
{
    return a.tag == ZY_VALUE_OBJECT && b.tag == ZY_VALUE_OBJECT && a.as.object == b.as.object;
}

static ZyValue zy_text(ZyHeap *heap, const char *text)
{
    size_t length = strlen(text);
#ifdef ZY_CLASSES_WITH_VALUE
    ZyValue value;
    assert(zy_text_new(heap, text, length, &value) == ZY_VAL_OK);
    return value;
#else
    /* ASCII fixture for the memory-only class test target. */
    ZyGcObject *object = zy_heap_alloc(heap, sizeof(ZyText) + length + 1, NULL, NULL);
    assert(object);
    ZyText *box = zy_gc_data(object);
    box->header.kind = ZY_OBJ_TEXT;
    box->length = length;
    memcpy(box->bytes, text, length + 1);
    return zy_from_object(object);
#endif
}

static const char *zy_bytes(ZyValue value)
{
    const ZyText *text = zy_payload(value, ZY_OBJ_TEXT);
    assert(strlen(text->bytes) == text->length);
    return text->bytes;
}

typedef struct {
    ZyObject header;
    ZyHeap *heap;
} ZyTestClosure;

static ZyValue zy_context(ZyHeap *heap)
{
    ZyGcObject *object = zy_heap_alloc(heap, sizeof(ZyTestClosure), NULL, NULL);
    assert(object);
    ZyTestClosure *closure = zy_gc_data(object);
    *closure = (ZyTestClosure){.header = {ZY_OBJ_CALLABLE}, .heap = heap};
    return zy_from_object(object);
}

static ZyHeap *zy_context_heap(ZyValue value)
{
    const ZyTestClosure *closure = zy_payload(value, ZY_OBJ_CALLABLE);
    return closure->heap;
}

static ZyValue zy_get(ZyInstance *self, const char *name)
{
    ZyValue attr;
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
static ZyClassStatus zy_init_user(ZyInstance *self, ZyValue closure,
                                  const ZyValue *args, size_t argc, ZyValue *out)
{
    (void)closure;
    (void)out;
    if (argc != 1) {
        return ZY_CLASS_BAD_ARITY;
    }
    return zy_instance_set(self, "name", args[0]);
}

static ZyClassStatus zy_greet(ZyInstance *self, ZyValue closure,
                              const ZyValue *args, size_t argc, ZyValue *out)
{
    (void)args;
    if (argc != 0) {
        return ZY_CLASS_BAD_ARITY;
    }
    ZyHeap *heap = zy_context_heap(closure);
    ZyValue name = zy_get(self, "name");
    char text[64];
    int length = snprintf(text, sizeof(text), "Hello %s", zy_bytes(name));
    assert(length > 0 && (size_t)length < sizeof(text));
    *out = zy_text(heap, text);
    return ZY_CLASS_OK;
}

static void zy_test_users(void)
{
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    ZyClass *user = zy_new_class(heap, "User", NULL);
    ZyValue context = zy_context(heap);
    ZyMember init = {.kind = ZY_MEMBER_METHOD, .as.method = zy_init_user};
    ZyMember greet = {.kind = ZY_MEMBER_METHOD, .value = context, .as.method = zy_greet};
    assert(zy_class_define(user, "init", init) == ZY_CLASS_OK);
    assert(zy_class_define(user, "greet", greet) == ZY_CLASS_OK);
    ZyClass *student = zy_new_class(heap, "Student", user);
    ZyValue ali = zy_text(heap, "Ali"), mina = zy_text(heap, "Mina");
    ZyInstance *first = NULL, *second = NULL;
    assert(zy_instance_new(user, &ali, 1, &first) == ZY_CLASS_OK);
    assert(zy_instance_new(student, &mina, 1, &second) == ZY_CLASS_OK);
    assert(zy_payload(zy_class_value(user), ZY_OBJ_CLASS) == user);
    assert(zy_payload(zy_instance_value(first), ZY_OBJ_INSTANCE) == first);
    assert(zy_same_object(zy_get(first, "name"), ali));
    assert(zy_same_object(zy_get(second, "name"), mina));
    ZyValue method = zy_get(first, "greet");
    zy_payload(method, ZY_OBJ_METHOD);
#ifdef ZY_CLASSES_WITH_VALUE
    bool equal;
    uint64_t hash;
    assert(zy_value_hash(method, &hash) == ZY_VAL_OK);
    assert(zy_value_equal(method, method, &equal) == ZY_VAL_OK && equal);
    assert(zy_value_equal(zy_instance_value(first), zy_instance_value(second),
                          &equal) == ZY_VAL_OK && !equal);
#endif
    ZyValue result = zy_nil();
    assert(zy_attribute_call(method, NULL, 0, &result) == ZY_CLASS_OK);
    assert(strcmp(zy_bytes(result), "Hello Ali") == 0);
    method = zy_get(second, "greet");
    zy_payload(method, ZY_OBJ_METHOD);
    assert(zy_attribute_call(method, NULL, 0, &result) == ZY_CLASS_OK);
    assert(strcmp(zy_bytes(result), "Hello Mina") == 0);
    assert(zy_attribute_call(method, &ali, 1, &result) == ZY_CLASS_BAD_ARITY);
    assert(strcmp(zy_bytes(result), "Hello Mina") == 0);
    ZyInstance *bad = first;
    assert(zy_instance_new(student, NULL, 0, &bad) == ZY_CLASS_BAD_ARITY && !bad);

    char field[] = "score";
    assert(zy_instance_set(first, field, zy_nil()) == ZY_CLASS_OK);
    field[0] = 'X';
    assert(zy_get(first, "score").tag == ZY_VALUE_NIL);
    ZyValue missing = method;
    assert(zy_instance_get(second, "score", &missing) == ZY_CLASS_NO_ATTRIBUTE);
    assert(zy_same_object(missing, method));
    assert(zy_instance_set(first, "greet", ali) == ZY_CLASS_OK);
    ZyValue plain = zy_get(first, "greet");
    assert(zy_same_object(plain, ali));
    assert(zy_attribute_call(plain, NULL, 0, &result) == ZY_CLASS_NOT_CALLABLE);
    zy_payload(zy_get(second, "greet"), ZY_OBJ_METHOD);
    zy_collect_all(heap);
}

static ZyClassStatus zy_speak(ZyInstance *self, ZyValue closure,
                              const ZyValue *args, size_t argc, ZyValue *out)
{
    (void)args;
    assert(self && argc == 0);
    *out = closure;
    return ZY_CLASS_OK;
}

static ZyClassStatus zy_exchange(ZyInstance *self, ZyValue closure,
                                 const ZyValue *args, size_t argc, ZyValue *out)
{
    assert(closure.tag == ZY_VALUE_LOGIC && closure.as.logic);
    assert(argc == 1);
    *out = zy_get(self, "slot");
    return zy_instance_set(self, "slot", args[0]);
}

static void zy_test_values(void)
{
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    ZyClass *box = zy_new_class(heap, "Box", NULL);
    ZyMember initial = {.kind = ZY_MEMBER_VALUE, .value = zy_whole(INT64_MIN)};
    ZyMember swap = {.kind = ZY_MEMBER_METHOD, .value = zy_logic(true), .as.method = zy_exchange};
    assert(zy_class_define(box, "slot", initial) == ZY_CLASS_OK);
    assert(zy_class_define(box, "swap", swap) == ZY_CLASS_OK);
    ZyInstance *self = zy_empty_instance(box);
    ZyValue method = zy_get(self, "swap");
    assert(zy_instance_set(self, "saved", method) == ZY_CLASS_OK);
    assert(zy_instance_set(self, "class", zy_class_value(box)) == ZY_CLASS_OK);
    assert(zy_instance_set(self, "rune", zy_rune(0x1F642)) == ZY_CLASS_OK);
    assert(zy_instance_set(self, "byte", zy_octet(255)) == ZY_CLASS_OK);
    ZyValue root = zy_instance_value(self);
    assert(zy_gc_add_source(heap, &root, zy_attribute_trace));
    /* The only path to the saved method is through the instance. */
    assert(zy_gc_collect(heap, NULL));
    assert(zy_same_object(zy_get(self, "class"), zy_class_value(box)));
    ZyValue rune = zy_get(self, "rune"), byte = zy_get(self, "byte");
    assert(rune.tag == ZY_VALUE_RUNE && rune.as.rune == 0x1F642);
    assert(byte.tag == ZY_VALUE_OCTET && byte.as.octet == 255);
    ZyValue arg = zy_real(-2.5);
    assert(zy_attribute_call(zy_get(self, "saved"), &arg, 1, &arg) == ZY_CLASS_OK);
    assert(arg.tag == ZY_VALUE_WHOLE && arg.as.whole == INT64_MIN);
    arg = zy_nil();
    assert(zy_attribute_call(method, &arg, 1, &arg) == ZY_CLASS_OK);
    assert(arg.tag == ZY_VALUE_REAL && arg.as.real == -2.5);
    assert(zy_get(self, "slot").tag == ZY_VALUE_NIL);
    assert(zy_gc_remove_root(heap, &root));
    zy_collect_all(heap);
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
    ZyValue sound = zy_nil();
    assert(zy_attribute_call(zy_get(pet, "speak"), NULL, 0, &sound) == ZY_CLASS_OK);
    assert(zy_same_object(sound, voice.value));
    voice.value = zy_text(heap, "Right");
    assert(zy_class_define(right, "speak", voice) == ZY_CLASS_OK);
    ZyValue inherited = zy_get(pet, "speak");
    zy_payload(inherited, ZY_OBJ_METHOD);
    voice.value = zy_text(heap, "Dog");
    assert(zy_class_define(dog, "speak", voice) == ZY_CLASS_OK);
    ZyValue override = zy_get(pet, "speak");
    assert(zy_attribute_call(override, NULL, 0, &sound) == ZY_CLASS_OK);
    assert(strcmp(zy_bytes(sound), "Dog") == 0);
    assert(zy_attribute_call(inherited, NULL, 0, &sound) == ZY_CLASS_OK);
    assert(strcmp(zy_bytes(sound), "Right") == 0);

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

static void zy_test_metaclasses(void)
{
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    ZyClass *meta = zy_new_class(heap, "Meta", NULL);
    ZyClass *audit = zy_new_class(heap, "Audit", meta);
    ZyClass *strict = zy_new_class(heap, "Strict", audit);
    ZyClass *other = zy_new_class(heap, "Meta", NULL);
    ZyClass *user = zy_new_class(heap, "User", NULL);
    assert(!zy_class_metaclass(user) && !zy_class_metaclass(NULL));
    size_t before = zy_heap_count(heap);
    assert(zy_class_set_metaclass(user, meta) == ZY_CLASS_OK);
    assert(zy_class_set_metaclass(user, meta) == ZY_CLASS_OK);
    assert(zy_class_set_metaclass(user, strict) == ZY_CLASS_READ_ONLY);
    assert(zy_class_metaclass(user) == meta && zy_class_mro_size(user) == 1);
    assert(zy_heap_count(heap) == before);

    ZyClass *student = zy_new_class(heap, "Student", user);
    assert(zy_class_metaclass(student) == meta);
    assert(zy_class_set_metaclass(student, meta) == ZY_CLASS_OK);
    ZyClass *admin = zy_new_class(heap, "Admin", student);
    /* A same-named class is unrelated. Failed binds preserve the inherited value. */
    assert(zy_class_set_metaclass(admin, other) == ZY_CLASS_BAD_INPUT);
    assert(zy_class_set_metaclass(admin, NULL) == ZY_CLASS_BAD_INPUT);
    assert(zy_class_metaclass(admin) == meta);
    assert(zy_class_set_metaclass(admin, strict) == ZY_CLASS_OK);
    assert(zy_class_metaclass(admin) == strict && zy_class_metaclass(student) == meta);
    assert(zy_class_mro_size(admin) == 3 && zy_class_mro_at(admin, 2) == user);
    ZyClass *owner = zy_new_class(heap, "Owner", admin);
    assert(zy_class_set_metaclass(owner, audit) == ZY_CLASS_BAD_INPUT);
    assert(zy_class_metaclass(owner) == strict);
    ZyClass *bases[] = {student, admin}, *out = owner;
    assert(zy_class_new(heap, "Bad", bases, 2, &out) == ZY_CLASS_BAD_INPUT && !out);
    zy_collect_all(heap);
}

static void zy_test_metaclass_gc(void)
{
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    ZyClass *meta = zy_new_class(heap, "Meta", NULL);
    ZyClass *user = zy_new_class(heap, "User", NULL);
    assert(zy_class_set_metaclass(user, meta) == ZY_CLASS_OK);
    /* A back edge must keep the cycle alive only while the instance is rooted. */
    ZyMember member = {.kind = ZY_MEMBER_VALUE, .value = zy_class_value(user)};
    assert(zy_class_define(meta, "owner", member) == ZY_CLASS_OK);
    assert(zy_class_lookup(user, "owner", &member) == ZY_CLASS_NO_ATTRIBUTE);
    ZyInstance *instance = zy_empty_instance(user);
    ZyGcObject *root = zy_instance_object(instance);
    assert(zy_gc_add_root(heap, &root));
    assert(zy_gc_external_refcount(zy_class_object(meta)) == 0);
    size_t reclaimed = SIZE_MAX;
    assert(zy_gc_collect(heap, &reclaimed) && reclaimed == 0);
    ZyClass *saved = zy_class_metaclass(zy_instance_class(instance));
    assert(saved == meta && zy_class_lookup(saved, "owner", &member) == ZY_CLASS_OK);
    assert(zy_same_object(member.value, zy_class_value(user)));
    assert(zy_gc_remove_root(heap, &root));
    zy_collect_all(heap);
}

#ifdef ZY_CLASSES_WITH_ADAPTER
/* Real resolver + factory + Umed classes + GC. The VM performs the bind
 * immediately after a successful create and before publishing the class. */
typedef struct {
    ZyHeap *heap;
    ZyClass *expected;
    unsigned calls;
    bool reject;
} ZyHookTest;

static bool zy_test_after(void *context, const ZyClassDeclaration *decl,
                          ZyClass *cls, ZyError *error)
{
    ZyHookTest *test = context;
    assert(test->calls == 1 && zy_gc_collect(test->heap, NULL));
    ++test->calls;
    ZyMember field;
    assert(zy_class_lookup(cls, "level", &field) == ZY_CLASS_OK && field.value.as.whole == 1);
    if (test->reject) {
        zy_error_set(error, ZY_ERROR_TYPE, ZY_PHASE_RUNTIME, decl->span, "hook error");
        return false;
    }
    return true;
}

static bool zy_test_resolve(void *context, ZyClass *meta, ZyMetaclassHooks *hooks, ZyError *error)
{
    ZyHookTest *test = context;
    assert(!zy_error_present(error) && meta == test->expected && !test->calls);
    ++test->calls;
    assert(zy_gc_collect(test->heap, NULL));
    *hooks = (ZyMetaclassHooks){.context = test, .after_create = zy_test_after};
    return true;
}

static void zy_test_adapter(void)
{
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    ZyClass *meta = zy_new_class(heap, "Meta", NULL);
    ZyClass *user = zy_new_class(heap, "User", NULL);
    assert(zy_class_set_metaclass(user, meta) == ZY_CLASS_OK);
    ZyMetaMember field = {.name = "level", .member = {.kind = ZY_MEMBER_VALUE, .value = zy_whole(1)}};
    ZyMetaClassSpec spec = {.name = "Student", .base = user, .member_count = 1, .members = &field,
                            .inherited_metaclass = zy_class_metaclass(user)};
    ZyHookTest test = {.heap = heap, .expected = meta, .reject = true};
    ZyClass *created = user;
    ZyError error;
    spec.metaclass = zy_new_class(heap, "Unrelated", NULL);
    assert(!zy_meta_class_create(heap, &spec, zy_test_resolve, &test, &created, &error));
    assert(!created && !test.calls && error.code == ZY_ERROR_METACLASS);

    spec.metaclass = NULL;
    assert(!zy_meta_class_create(heap, &spec, zy_test_resolve, &test, &created, &error));
    assert(!created && test.calls == 2 && error.code == ZY_ERROR_TYPE);
    assert(strcmp(error.message, "hook error") == 0);

    spec.metaclass = zy_new_class(heap, "Audit", meta);
    test = (ZyHookTest){.heap = heap, .expected = spec.metaclass};
    assert(zy_meta_class_create(heap, &spec, zy_test_resolve, &test, &created, &error));
    assert(created && test.calls == 2 && !zy_error_present(&error));
    assert(zy_class_set_metaclass(created, spec.metaclass) == ZY_CLASS_OK);
    ZyValue published = zy_class_value(created);
    assert(zy_gc_add_source(heap, &published, zy_attribute_trace));
    assert(zy_meta_class_release(heap, created));
    assert(zy_gc_collect(heap, NULL));
    assert(zy_meta_class_view(published) == created);
    assert(zy_class_metaclass(created) == test.expected);
    assert(strcmp(zy_class_name(zy_class_metaclass(created)), "Audit") == 0);
    assert(zy_class_metaclass(user) == meta);
    assert(zy_gc_remove_root(heap, &published));
    zy_collect_all(heap);
}
#endif

static ZyClassStatus zy_get_default(ZyInstance *self, ZyValue closure, ZyValue *out)
{
    (void)self;
    *out = closure;
    return ZY_CLASS_OK;
}

static ZyClassStatus zy_get_backing(ZyInstance *self, ZyValue closure, ZyValue *out)
{
    ZyValue field;
    ZyClassStatus status = zy_instance_get(self, "_name", &field);
    *out = status == ZY_CLASS_OK ? field : closure;
    return status;
}

static ZyClassStatus zy_set_backing(ZyInstance *self, ZyValue closure, ZyValue value)
{
    (void)closure;
    return value.tag != ZY_VALUE_NIL ? zy_instance_set(self, "_name", value) : ZY_CLASS_BAD_INPUT;
}

static void zy_test_descriptors(void)
{
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    ZyClass *base = zy_new_class(heap, "Base", NULL);
    ZyClass *child = zy_new_class(heap, "Child", base);
    ZyInstance *self = zy_empty_instance(child);
    ZyValue fallback = zy_text(heap, "fallback");
    ZyValue local = zy_text(heap, "own");
    ZyMember member = {.kind = ZY_MEMBER_DESCRIPTOR, .value = fallback,
                       .as.descriptor = {zy_get_default, NULL}};
    assert(zy_class_define(base, "name", member) == ZY_CLASS_OK);
    assert(zy_same_object(zy_get(self, "name"), fallback));
    assert(zy_instance_set(self, "name", local) == ZY_CLASS_OK);
    assert(zy_same_object(zy_get(self, "name"), local));

    member.kind = ZY_MEMBER_PROPERTY;
    assert(zy_class_define(base, "name", member) == ZY_CLASS_OK);
    assert(zy_same_object(zy_get(self, "name"), fallback));
    assert(zy_instance_set(self, "name", local) == ZY_CLASS_READ_ONLY);
    member.as.descriptor.get = zy_get_backing;
    member.as.descriptor.set = zy_set_backing;
    assert(zy_class_define(base, "name", member) == ZY_CLASS_OK);
    ZyMember raw;
    assert(zy_class_lookup(child, "name", &raw) == ZY_CLASS_OK);
    assert(raw.kind == ZY_MEMBER_PROPERTY && raw.as.descriptor.get == zy_get_backing);
    ZyValue attr = local;
    assert(zy_instance_get(self, "name", &attr) == ZY_CLASS_NO_ATTRIBUTE);
    assert(zy_same_object(attr, local));
    ZyValue updated = zy_text(heap, "updated");
    assert(zy_instance_set(self, "name", updated) == ZY_CLASS_OK);
    assert(zy_same_object(zy_get(self, "name"), updated));
    assert(zy_same_object(zy_get(self, "_name"), updated));
    assert(zy_instance_set(self, "name", zy_nil()) == ZY_CLASS_BAD_INPUT);
    assert(zy_same_object(zy_get(self, "name"), updated));

    /* A subclass's ordinary definition hides even a base property. */
    ZyMember plain = {.kind = ZY_MEMBER_VALUE, .value = fallback};
    assert(zy_class_define(child, "name", plain) == ZY_CLASS_OK);
    assert(zy_same_object(zy_get(self, "name"), local));
    ZyInstance *fresh = zy_empty_instance(child);
    assert(zy_same_object(zy_get(fresh, "name"), fallback));
    assert(zy_instance_set(fresh, "name", updated) == ZY_CLASS_OK);
    assert(zy_same_object(zy_get(fresh, "name"), updated));
    assert(zy_same_object(zy_get(self, "name"), local));
    zy_collect_all(heap);
}

static ZyClassStatus zy_replace_during_call(ZyInstance *self, ZyValue closure,
                                            const ZyValue *args, size_t argc,
                                            ZyValue *out)
{
    ZyHeap *heap = zy_context_heap(closure);
    ZyMember replacement = {.kind = ZY_MEMBER_VALUE};
    assert(zy_class_define(zy_instance_class(self), "run", replacement) == ZY_CLASS_OK);
    assert(zy_gc_collect(heap, NULL));
    assert(zy_context_heap(closure) == heap);
    assert(zy_same_object(zy_get(self, "cycle"), zy_instance_value(self)));
    if (argc) {
        assert(argc == 3 && args[1].tag == ZY_VALUE_WHOLE && args[1].as.whole == 42);
        assert(zy_same_object(args[0], args[2]));
        assert(strcmp(zy_bytes(args[0]), "inside") == 0);
    }
    *out = closure;
    return ZY_CLASS_OK;
}

static ZyClassStatus zy_collect_on_set(ZyInstance *self, ZyValue closure, ZyValue value)
{
    ZyHeap *heap = zy_context_heap(closure);
    assert(zy_gc_collect(heap, NULL));
    assert(strcmp(zy_bytes(value), "live") == 0);
    return zy_instance_set(self, "_data", value);
}

static void zy_test_gc(void)
{
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    ZyClass *base = zy_new_class(heap, "Base", NULL);
    ZyClass *derived = zy_new_class(heap, "Derived", base);
    ZyInstance *self = zy_empty_instance(derived);
    ZyValue closure = zy_context(heap);
    ZyMember method = {.kind = ZY_MEMBER_METHOD, .value = closure,
                       .as.method = zy_replace_during_call};
    assert(zy_class_define(derived, "run", method) == ZY_CLASS_OK);
    assert(zy_instance_set(self, "cycle", zy_instance_value(self)) == ZY_CLASS_OK);
    ZyValue bound = zy_get(self, "run");
    ZyValue result = zy_nil();
    assert(zy_attribute_call(bound, NULL, 0, &result) == ZY_CLASS_OK);
    assert(zy_same_object(result, closure));
    assert(zy_gc_external_refcount(closure.as.object) == 0);
    assert(zy_gc_external_refcount(zy_instance_object(self)) == 0);

    /* A saved bound method keeps both its receiver and replaced closure. */
    assert(zy_gc_add_source(heap, &bound, zy_attribute_trace));
    size_t reclaimed = SIZE_MAX;
    assert(zy_gc_collect(heap, &reclaimed) && reclaimed == 0);
    assert(strcmp(zy_class_name(zy_class_mro_at(zy_instance_class(self), 1)), "Base") == 0);
    ZyValue text = zy_text(heap, "inside");
    ZyValue args[] = {text, zy_whole(42), text};
    assert(zy_attribute_call(bound, args, 3, &args[0]) == ZY_CLASS_OK);
    assert(zy_same_object(args[0], closure));
    assert(zy_gc_external_refcount(text.as.object) == 0);
    assert(zy_gc_external_refcount(bound.as.object) == 0);
    assert(zy_gc_remove_root(heap, &bound));
    ZyMember property = {.kind = ZY_MEMBER_PROPERTY, .value = closure,
                         .as.descriptor = {zy_get_default, zy_collect_on_set}};
    assert(zy_class_define(base, "data", property) == ZY_CLASS_OK);
    assert(zy_instance_set(self, "data", zy_text(heap, "live")) == ZY_CLASS_OK);
    ZyGcObject *root = zy_instance_object(self);
    assert(zy_gc_add_root(heap, &root));
    assert(zy_gc_collect(heap, &reclaimed) && reclaimed == 0);
    assert(strcmp(zy_bytes(zy_get(self, "_data")), "live") == 0);
    assert(zy_gc_remove_root(heap, &root));
    zy_collect_all(heap);
}

static ZyClassStatus zy_invalid_result(ZyInstance *self, ZyValue closure, ZyValue *out)
{
    (void)self;
    (void)closure;
    *out = zy_from_object(NULL);
    return ZY_CLASS_OK;
}

static void zy_test_bad_input(void)
{
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    ZyHeap *other = zy_heap_create(zy_default_allocator());
    ZyClass *base = zy_new_class(heap, "Base", NULL);
    ZyClass *foreign = zy_new_class(other, "Foreign", NULL);
    ZyInstance *self = zy_empty_instance(base);
    ZyClass *out = base, *absent = NULL;
    assert(zy_class_set_metaclass(NULL, base) == ZY_CLASS_BAD_INPUT);
    assert(zy_class_set_metaclass(base, base) == ZY_CLASS_BAD_INPUT);
    assert(zy_class_set_metaclass(base, foreign) == ZY_CLASS_BAD_INPUT);
    assert(!zy_class_metaclass(base));
    assert(zy_class_set_metaclass(base, NULL) == ZY_CLASS_OK);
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
    assert(zy_class_value(NULL).tag == ZY_VALUE_NIL && zy_instance_value(NULL).tag == ZY_VALUE_NIL);
    ZyMember bad[] = {
        {.kind = (ZyMemberKind)99},
        {.kind = ZY_MEMBER_METHOD},
        {.kind = ZY_MEMBER_PROPERTY},
        {.kind = ZY_MEMBER_DESCRIPTOR, .as.descriptor = {zy_get_default, zy_set_backing}},
        {.kind = ZY_MEMBER_VALUE, .value = zy_from_object(NULL)},
        {.kind = ZY_MEMBER_VALUE, .value = {.tag = (ZyValueTag)99}},
        {.kind = ZY_MEMBER_VALUE, .value = zy_class_value(foreign)}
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
    assert(zy_instance_set(self, "x", zy_class_value(foreign)) == ZY_CLASS_BAD_INPUT);
    assert(zy_instance_set(self, NULL, zy_nil()) == ZY_CLASS_BAD_INPUT);
    assert(zy_instance_set(NULL, "x", zy_nil()) == ZY_CLASS_BAD_INPUT);
    ZyValue attr;
    assert(zy_instance_get(self, "x", &attr) == ZY_CLASS_NO_ATTRIBUTE);
    assert(zy_instance_get(self, "x", NULL) == ZY_CLASS_BAD_INPUT);
    assert(zy_instance_get(NULL, "x", &attr) == ZY_CLASS_BAD_INPUT);
    ZyMember property = {.kind = ZY_MEMBER_PROPERTY,
                         .as.descriptor = {zy_get_backing, zy_set_backing}};
    assert(zy_class_define(base, "p", property) == ZY_CLASS_OK);
    assert(zy_instance_set(self, "p", zy_class_value(foreign)) == ZY_CLASS_BAD_INPUT);
    property.as.descriptor.get = zy_invalid_result;
    assert(zy_class_define(base, "p", property) == ZY_CLASS_OK);
    attr = zy_whole(7);
    assert(zy_instance_get(self, "p", &attr) == ZY_CLASS_BAD_INPUT);
    assert(attr.tag == ZY_VALUE_WHOLE && attr.as.whole == 7);
    ZyValue value = zy_class_value(base);
    ZyInstance *bad_instance = self;
    assert(zy_instance_new(base, NULL, 0, NULL) == ZY_CLASS_BAD_INPUT);
    assert(zy_instance_new(NULL, NULL, 0, &bad_instance) == ZY_CLASS_BAD_INPUT && !bad_instance);
    assert(zy_instance_new(base, NULL, 1, &bad_instance) == ZY_CLASS_BAD_INPUT);
    assert(zy_instance_new(base, &value, 1, &bad_instance) == ZY_CLASS_BAD_ARITY);
    assert(zy_class_define(base, "init", raw) == ZY_CLASS_OK);
    assert(zy_instance_new(base, NULL, 0, &bad_instance) == ZY_CLASS_NOT_CALLABLE);
    ZyValue invalid = zy_from_object(NULL);
    assert(zy_attribute_call(invalid, NULL, 0, &value) == ZY_CLASS_BAD_INPUT);
    assert(zy_attribute_call(zy_nil(), NULL, 0, &value) == ZY_CLASS_NOT_CALLABLE);
    assert(zy_attribute_call(zy_class_value(base), NULL, 0, &value) == ZY_CLASS_NOT_CALLABLE);
    assert(zy_attribute_call(zy_instance_value(self), NULL, 0, &value) == ZY_CLASS_NOT_CALLABLE);
    ZyMember method = {.kind = ZY_MEMBER_METHOD, .as.method = zy_speak};
    assert(zy_class_define(base, "test", method) == ZY_CLASS_OK);
    ZyValue bound = zy_get(self, "test");
    assert(zy_attribute_call(bound, NULL, 1, &value) == ZY_CLASS_BAD_INPUT);
    assert(zy_attribute_call(bound, &value, SIZE_MAX, &value) == ZY_CLASS_BAD_INPUT);
    assert(zy_attribute_call(bound, NULL, 0, NULL) == ZY_CLASS_BAD_INPUT);
    ZyValue args[] = {zy_instance_value(self), zy_whole(1), zy_class_value(foreign)};
    assert(zy_attribute_call(bound, args, 3, &value) == ZY_CLASS_BAD_INPUT);
    assert(zy_same_object(value, zy_class_value(base)));
    assert(zy_gc_external_refcount(bound.as.object) == 0);
    assert(zy_gc_external_refcount(zy_instance_object(self)) == 0);
    assert(zy_gc_external_refcount(zy_class_object(foreign)) == 0);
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
    ZyValue arg = zy_text(heap, "unchanged");
    assert(zy_instance_set(existing, "field", arg) == ZY_CLASS_OK);
    ZyMember method = {.kind = ZY_MEMBER_METHOD, .as.method = zy_speak};
    assert(zy_class_define(a, "speak", method) == ZY_CLASS_OK);
    storage.remaining = 0;
    ZyValue result = zy_whole(42);
    assert(zy_instance_get(existing, "speak", &result) == ZY_CLASS_OOM);
    assert(result.tag == ZY_VALUE_WHOLE && result.as.whole == 42);
    size_t before = zy_heap_count(heap);
    ZyClass *cls = b;
    assert(zy_class_new(heap, "C", bases, 2, &cls) == ZY_CLASS_OOM && !cls);
    assert(zy_class_set_metaclass(a, b) == ZY_CLASS_OK);
    assert(zy_class_metaclass(a) == b && zy_heap_count(heap) == before);
    assert(zy_class_new(heap, "Child", &a, 1, &cls) == ZY_CLASS_OOM && !cls);
    ZyInstance *self = existing;
    assert(zy_instance_new(b, NULL, 0, &self) == ZY_CLASS_OOM && !self);
    ZyMember init = {.kind = ZY_MEMBER_METHOD, .as.method = zy_init_user};
    assert(zy_class_define(a, "init", init) == ZY_CLASS_OOM);
    assert(zy_instance_set(existing, "new", arg) == ZY_CLASS_OOM);
    assert(zy_same_object(zy_get(existing, "field"), arg) && zy_heap_count(heap) == before);
    assert(zy_instance_set(existing, "field", zy_nil()) == ZY_CLASS_OK);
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
    zy_test_values();
    zy_test_c3();
    zy_test_metaclasses();
    zy_test_metaclass_gc();
#ifdef ZY_CLASSES_WITH_ADAPTER
    zy_test_adapter();
#endif
    zy_test_descriptors();
    zy_test_gc();
    zy_test_bad_input();
    zy_test_oom();
    puts("OK: classes, metaclasses, instances, bound methods, ZyValue, init, C3, descriptors, "
         "GC, invalid input, OOM");
    return 0;
}
