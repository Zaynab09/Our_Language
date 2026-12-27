#include "vm_internal.h"
#include "collection_roots.h"
#include "zyron/collection.h"
#include "zyron/conversion.h"

#include <stdlib.h>
#include <string.h>

static bool length_of(VM *vm, ZyValue value, uint64_t *out)
{
    if (value.tag == ZY_VALUE_OBJECT) {
        ZyGcObject *object = value.as.object;
        switch (zy_object_kind(value)) {
        case ZY_OBJ_TEXT: {
            /* Text is validated UTF-8. Count scalar values, including NUL. */
            const ZyText *text = zy_text_view(value);
            uint64_t count = 0;
            for (size_t i = 0; i < text->length; i++)
                if (((unsigned char)text->bytes[i] & 0xc0) != 0x80) count++;
            *out = count;
            return true;
        }
        case ZY_OBJ_LIST: *out = zy_list_length(zy_gc_collection_data(object)); return true;
        case ZY_OBJ_TUPLE: *out = zy_tuple_length(zy_gc_collection_data(object)); return true;
        case ZY_OBJ_MAP: *out = zy_map_length(zy_gc_collection_data(object)); return true;
        case ZY_OBJ_SET: *out = zy_set_length(zy_gc_collection_data(object)); return true;
        case ZY_OBJ_VECTOR: *out = zy_vector_length(zy_gc_collection_data(object)); return true;
        case ZY_OBJ_SPAN: {
            const ZySpanObject *range = zy_gc_data(object);
            *out = zy_span_length(range->span);
            return true;
        }
        default: break;
        }
    }
    return zy_vm_error(vm, ZY_ERROR_TYPE, "len expects text or a collection, got %s",
                       zy_type_name(zy_value_type(value)));
}

bool zy_vm_length(VM *vm, ZyValue receiver, ZyValue *out)
{
    uint64_t length;
    if (!length_of(vm, receiver, &length)) return false;
    if (length > INT64_MAX) return zy_vm_error(vm, ZY_ERROR_OVERFLOW, "length exceeds whole");
    *out = zy_whole((int64_t)length);
    return true;
}

static bool collection_error(VM *vm, ZyCollStatus status)
{
    switch (status) {
    case ZY_COLL_OOM: return zy_vm_error(vm, ZY_ERROR_MEMORY, "allocating collection");
    case ZY_COLL_INDEX: return zy_vm_error(vm, ZY_ERROR_INDEX, "index out of range");
    case ZY_COLL_NO_KEY: return zy_vm_error(vm, ZY_ERROR_KEY, "missing map key");
    case ZY_COLL_UNHASHABLE: return zy_vm_error(vm, ZY_ERROR_TYPE, "unhashable value");
    case ZY_COLL_ERROR: return zy_vm_error(vm, ZY_ERROR_RECURSION, "value nesting limit");
    default: return zy_vm_error(vm, ZY_ERROR_RUNTIME, "collection operation failed");
    }
}

static bool publishable(VM *vm, ZyValue value)
{
    return !vm->provisional || zy_meta_class_view(value) != vm->provisional ||
           zy_vm_error(vm, ZY_ERROR_METACLASS, "cannot publish an unfinished class");
}

/* GET_ATTR binds a native method before CALL evaluates its arguments. Use
 * a regular captured cell so the receiver survives storage, await and GC.
 * Function identity distinguishes these methods from same-named user code. */
struct ZyCollectionMethod {
    ZyObjectKind owner;
    ZyFunction fn;
    enum {
        METHOD_APPEND, METHOD_INSERT, METHOD_REMOVE, METHOD_LENGTH,
        METHOD_GET, METHOD_SET, METHOD_HAS, METHOD_ADD
    } action;
};

static const ZyCollectionMethod methods[] = {
    {ZY_OBJ_LIST, {.name = "append", .arity = 1}, METHOD_APPEND},
    {ZY_OBJ_LIST, {.name = "insert", .arity = 2}, METHOD_INSERT},
    {ZY_OBJ_LIST, {.name = "remove", .arity = 1}, METHOD_REMOVE},
    {ZY_OBJ_LIST, {.name = "len",    .arity = 0}, METHOD_LENGTH},
    {ZY_OBJ_MAP,  {.name = "get",    .arity = 1}, METHOD_GET},
    {ZY_OBJ_MAP,  {.name = "set",    .arity = 2}, METHOD_SET},
    {ZY_OBJ_MAP,  {.name = "has",    .arity = 1}, METHOD_HAS},
    {ZY_OBJ_MAP,  {.name = "remove", .arity = 1}, METHOD_REMOVE},
    {ZY_OBJ_MAP,  {.name = "len",    .arity = 0}, METHOD_LENGTH},
    {ZY_OBJ_SET,  {.name = "add",    .arity = 1}, METHOD_ADD},
    {ZY_OBJ_SET,  {.name = "has",    .arity = 1}, METHOD_HAS},
    {ZY_OBJ_SET,  {.name = "remove", .arity = 1}, METHOD_REMOVE},
    {ZY_OBJ_SET,  {.name = "len",    .arity = 0}, METHOD_LENGTH}
};

const ZyCollectionMethod *zy_vm_collection_method(const ZyClosure *closure)
{
    if (closure->cell_count != 1) return NULL;
    for (size_t i = 0; i < sizeof methods / sizeof *methods; ++i)
        if (closure->function == &methods[i].fn) return &methods[i];
    return NULL;
}

bool zy_vm_bind_collection(VM *vm, ZyOpcode op, size_t slot, const char *name)
{
    ZyValue *target = vm->state.stack + slot;
    ZyObjectKind kind = zy_object_kind(*target);
    const char *type = zy_type_name(zy_value_type(*target));
    if (op != ZY_BC_GET_ATTR)
        return zy_vm_error(vm, ZY_ERROR_ATTRIBUTE, "cannot set attribute '%.80s' on %s", name, type);
    for (size_t i = 0; i < sizeof methods / sizeof *methods; ++i) {
        const ZyCollectionMethod *method = &methods[i];
        if (method->owner != kind || strcmp(method->fn.name, name)) continue;
        ZyGcObject *cell = zy_cell_new(vm->state.heap, *target);
        if (!cell) return zy_vm_value_error(vm, ZY_VAL_OOM);
        *target = zy_from_object(cell);
        ZyCapture receiver = {.index = 0, .from_local = true};
        ZyGcObject *bound = zy_closure_new(vm->state.heap, &method->fn, &receiver, 1, target, NULL);
        if (!bound) return zy_vm_value_error(vm, ZY_VAL_OOM);
        *target = zy_from_object(bound);
        return true;
    }
    return zy_vm_error(vm, ZY_ERROR_ATTRIBUTE, "%s has no attribute '%.80s'", type, name);
}

bool zy_vm_call_collection(VM *vm, const ZyCollectionMethod *method,
                           const ZyClosure *closure, size_t argc)
{
    const ZyCell *cell = zy_gc_data(closure->cells[0]);
    ZyValue receiver = cell->value;
    if (argc != method->fn.arity)
        return zy_vm_error(vm, ZY_ERROR_TYPE, "wrong number of arguments to %s.%s: got %zu",
                           zy_type_name(zy_value_type(receiver)), method->fn.name, argc);
    size_t slot = vm->state.top - argc - 1;
    const ZyValue *args = vm->state.stack + slot + 1;
    void *data = zy_gc_collection_data(receiver.as.object);
    ZyValue result = zy_nil();
    ZyCollStatus status = ZY_COLL_OK;
    size_t index = 0;
    if (method->owner == ZY_OBJ_LIST &&
        (method->action == METHOD_INSERT || method->action == METHOD_REMOVE)) {
        if (args[0].tag != ZY_VALUE_WHOLE)
            return zy_vm_error(vm, ZY_ERROR_TYPE, "index must be whole");
        if (args[0].as.whole < 0 || (uint64_t)args[0].as.whole > SIZE_MAX)
            return collection_error(vm, ZY_COLL_INDEX);
        index = (size_t)args[0].as.whole;
    }
    switch (method->action) {
    case METHOD_APPEND:
        if (!publishable(vm, args[0])) return false;
        status = zy_list_append(data, args);
        break;
    case METHOD_INSERT:
        if (!publishable(vm, args[1])) return false;
        status = zy_list_insert(data, index, &args[1]);
        break;
    case METHOD_REMOVE:
        if (method->owner == ZY_OBJ_LIST) status = zy_list_remove(data, index, NULL);
        else if (method->owner == ZY_OBJ_MAP) status = zy_map_remove(data, args, NULL);
        else {
            status = zy_set_remove(data, args);
            if (status == ZY_COLL_NO_KEY) return zy_vm_error(vm, ZY_ERROR_KEY, "missing set item");
        }
        break;
    case METHOD_LENGTH:
        if (!zy_vm_length(vm, receiver, &result)) return false;
        break;
    case METHOD_GET: {
        const void *item;
        status = zy_map_get(data, args, &item);
        if (status == ZY_COLL_OK) result = *(const ZyValue *)item;
        else if (status == ZY_COLL_NO_KEY) status = ZY_COLL_OK; /* get defaults to nil */
        break;
    }
    case METHOD_SET:
        if (!publishable(vm, args[0]) || !publishable(vm, args[1])) return false;
        status = zy_map_set(data, args, &args[1]);
        break;
    case METHOD_HAS: {
        bool found;
        status = method->owner == ZY_OBJ_MAP ? zy_map_contains(data, args, &found)
                                             : zy_set_contains(data, args, &found);
        if (status == ZY_COLL_OK) result = zy_logic(found);
        break;
    }
    case METHOD_ADD:
        if (!publishable(vm, args[0])) return false;
        status = zy_set_add(data, args, NULL);
        break;
    }
    if (status != ZY_COLL_OK) return collection_error(vm, status);
    vm->state.stack[slot] = result;
    vm->state.top = slot + 1;
    return true;
}

static ZyGcObject *new_tuple(VM *vm, const ZyValue *items, size_t count)
{
    ZyTuple *tuple;
    if (zy_tuple_new(zy_value_item_type(), items, count, &tuple) != ZY_COLL_OK) return NULL;
    ZyGcObject *object = zy_gc_adopt_tuple(vm->state.heap, tuple, zy_gc_trace_value);
    if (!object) zy_tuple_free(tuple);
    return object;
}

static ZyGcObject *new_vector(VM *vm, const ZyValue *items, size_t count, ZyType type)
{
    ZyVector *vector;
    if (zy_vector_new(zy_value_item_type(), items, count, &vector) != ZY_COLL_OK) return NULL;
    ZyGcObject *object = zy_gc_adopt_typed_vector(vm->state.heap, vector, zy_gc_trace_value, type);
    if (!object) zy_vector_free(vector);
    return object;
}

static bool vector_item(VM *vm, ZyType expected, ZyValue value, size_t index, ZyValue *out)
{
    ZyValueStatus status = zy_type_coerce(expected, value, out);
    if (status == ZY_VAL_BAD_TYPE)
        return zy_vm_error(vm, ZY_ERROR_TYPE, "vector element %zu: expected %s, got %s",
                           index, zy_type_name(expected), zy_type_name(zy_value_type(value)));
    return status == ZY_VAL_OK || zy_vm_value_error(vm, status);
}

/* Mutable vectors are invariant. Rebinding a vector must not change how
 * an existing alias checks its writes, even if the vector is empty. */
static bool check_vector(VM *vm, ZyType expected)
{
    ZyValue value = vm->state.stack[vm->state.top - 1];
    if (zy_value_type(value) != ZY_TYPE_VECTOR)
        return zy_vm_error(vm, ZY_ERROR_TYPE, "expected vector[%s], got %s",
                           zy_type_name(expected), zy_type_name(zy_value_type(value)));
    ZyType actual = zy_gc_vector_type(value.as.object);
    return actual == expected ||
           zy_vm_error(vm, ZY_ERROR_TYPE, "expected vector[%s], got vector[%s]",
                       zy_type_name(expected), zy_type_name(actual));
}

static ZyGcObject *new_table(VM *vm, bool is_map)
{
    if (is_map) {
        ZyMap *map;
        if (zy_map_new(zy_value_item_type(), sizeof(ZyValue), &map) != ZY_COLL_OK) return NULL;
        ZyGcObject *object = zy_gc_adopt_map(vm->state.heap, map, zy_gc_trace_value, zy_gc_trace_value);
        if (!object) zy_map_free(map);
        return object;
    }
    ZySet *set;
    if (zy_set_new(zy_value_item_type(), &set) != ZY_COLL_OK) return NULL;
    ZyGcObject *object = zy_gc_adopt_set(vm->state.heap, set, zy_gc_trace_value);
    if (!object) zy_set_free(set);
    return object;
}

static bool build(VM *vm, ZyOpcode op, uint32_t argument)
{
    size_t count = op == ZY_BC_BUILD_VECTOR ? zy_vector_count(argument) : argument;
    size_t base = vm->state.top - (op == ZY_BC_BUILD_MAP ? 2 * count : count);
    ZyValue *items = vm->state.stack + base;
    for (size_t i = base; i < vm->state.top; i++)
        if (!publishable(vm, vm->state.stack[i])) return false;

    ZyGcObject *object;
    if (op == ZY_BC_BUILD_TUPLE) {
        object = new_tuple(vm, items, count);
    } else if (op == ZY_BC_BUILD_VECTOR) {
        ZyType type = zy_vector_element(argument);
        for (size_t i = 0; i < count; i++)
            if (!vector_item(vm, type, items[i], i, &items[i])) return false;
        object = new_vector(vm, items, count, type);
    } else {
        object = op == ZY_BC_BUILD_LIST ? zy_gc_value_list_new(vm->state.heap)
                                       : new_table(vm, op == ZY_BC_BUILD_MAP);
        if (!object) return collection_error(vm, ZY_COLL_OOM);
        void *data = zy_gc_collection_data(object);
        for (size_t i = 0; i < count; i++) {
            ZyCollStatus status;
            if (op == ZY_BC_BUILD_LIST) status = zy_list_append(data, &items[i]);
            else if (op == ZY_BC_BUILD_SET) status = zy_set_add(data, &items[i], NULL);
            else status = zy_map_set(data, &items[2 * i], &items[2 * i + 1]);
            if (status != ZY_COLL_OK) return collection_error(vm, status);
        }
    }
    if (!object) return collection_error(vm, ZY_COLL_OOM);
    items[0] = zy_from_object(object);
    vm->state.top = base + 1;
    return true;
}

/* set() and set(iterable). A generator may grow the stack and run GC, so
 * keep the result and the iterator in traced slots for the entire loop. */
bool zy_vm_set(VM *vm, size_t argc)
{
    size_t slot = vm->state.top - argc - 1;
    if (argc && !zy_vm_iteration(vm, ZY_BC_ITER, 0)) return false;
    ZyGcObject *object = new_table(vm, false);
    if (!object) return collection_error(vm, ZY_COLL_OOM);
    vm->state.stack[slot] = zy_from_object(object);
    if (argc) {
        ZySet *set = zy_gc_collection_data(object);
        for (;;) {
            ZyValue value;
            bool done;
            if (!zy_vm_advance(vm, &value, &done)) return false;
            if (done) break;
            if (!publishable(vm, value)) return false;
            ZyCollStatus status = zy_set_add(set, &value, NULL);
            if (status != ZY_COLL_OK) return collection_error(vm, status);
        }
        vm->state.top = slot + 1;
    }
    return true;
}

static size_t next_char(const ZyText *text, size_t pos)
{
    do { pos++; } while (pos < text->length && ((unsigned char)text->bytes[pos] & 0xc0) == 0x80);
    return pos;
}

static size_t previous_char(const ZyText *text, size_t pos)
{
    do { pos--; } while (pos && ((unsigned char)text->bytes[pos] & 0xc0) == 0x80);
    return pos;
}

static bool get_text(VM *vm, const ZyText *text, uint64_t index, ZyValue *out)
{
    size_t pos = 0;
    for (uint64_t i = 0; i < index && pos < text->length; i++) pos = next_char(text, pos);
    if (pos == text->length) return collection_error(vm, ZY_COLL_INDEX);
    ZyValueStatus status = zy_text_new(vm->state.heap, text->bytes + pos, next_char(text, pos) - pos, out);
    return status == ZY_VAL_OK || zy_vm_value_error(vm, status);
}

static ZyCollStatus sequence_get(ZyObjectKind kind, const void *data, size_t index, const void **out)
{
    if (kind == ZY_OBJ_LIST) return zy_list_get(data, index, out);
    if (kind == ZY_OBJ_VECTOR) return zy_vector_get(data, index, out);
    return zy_tuple_get(data, index, out);
}

static bool subscript(VM *vm, bool store)
{
    size_t base = vm->state.top - (store ? 3u : 2u);
    ZyValue *args = vm->state.stack + base;
    ZyValue source = args[0];
    if (source.tag != ZY_VALUE_OBJECT)
        return zy_vm_error(vm, ZY_ERROR_TYPE, "value does not support indexing");
    ZyObjectKind kind = zy_object_kind(source);
    if (store && !publishable(vm, args[2])) return false;
    const void *item = NULL;
    ZyCollStatus status = ZY_COLL_OK;
    if (kind == ZY_OBJ_MAP) {
        ZyMap *map = zy_gc_collection_data(source.as.object);
        if (store && !publishable(vm, args[1])) return false;
        status = store ? zy_map_set(map, &args[1], &args[2]) : zy_map_get(map, &args[1], &item);
    } else {
        if (kind != ZY_OBJ_LIST && kind != ZY_OBJ_TUPLE && kind != ZY_OBJ_VECTOR &&
            kind != ZY_OBJ_TEXT && kind != ZY_OBJ_SPAN)
            return zy_vm_error(vm, ZY_ERROR_TYPE, "value does not support indexing");
        if (store && kind != ZY_OBJ_LIST && kind != ZY_OBJ_VECTOR)
            return zy_vm_error(vm, ZY_ERROR_TYPE, "%s is immutable", zy_type_name(zy_value_type(source)));
        if (args[1].tag != ZY_VALUE_WHOLE)
            return zy_vm_error(vm, ZY_ERROR_TYPE, "index must be whole");
        if (args[1].as.whole < 0) return collection_error(vm, ZY_COLL_INDEX);
        uint64_t index = (uint64_t)args[1].as.whole;
        if (kind == ZY_OBJ_TEXT) {
            if (!get_text(vm, zy_text_view(source), index, args)) return false;
        } else if (kind == ZY_OBJ_SPAN) {
            const ZySpanObject *range = zy_gc_data(source.as.object);
            int64_t number;
            status = zy_span_get(range->span, index, &number);
            if (status == ZY_COLL_OK) args[0] = zy_whole(number);
        } else {
            if (index > SIZE_MAX) return collection_error(vm, ZY_COLL_INDEX);
            void *data = zy_gc_collection_data(source.as.object);
            if (!store) status = sequence_get(kind, data, (size_t)index, &item);
            else if (kind == ZY_OBJ_VECTOR) {
                if (index >= zy_vector_length(data)) return collection_error(vm, ZY_COLL_INDEX);
                ZyValue converted;
                if (!vector_item(vm, zy_gc_vector_type(source.as.object), args[2],
                                 (size_t)index, &converted)) return false;
                status = zy_vector_set(data, (size_t)index, &converted);
            } else status = zy_list_set(data, (size_t)index, &args[2]);
        }
    }
    if (status != ZY_COLL_OK) return collection_error(vm, status);
    if (item) args[0] = *(const ZyValue *)item;
    vm->state.top = base + (store ? 0u : 1u);
    return true;
}

/* Clamp explicit negative bounds relative to the end. With a negative
 * step the omitted stop is -1, distinct from an explicit -1. */
static int64_t slice_bound(ZyValue bound, int64_t length, bool reverse, bool start)
{
    int64_t low = reverse ? -1 : 0, high = length + low;
    if (bound.tag == ZY_VALUE_NIL) return start == reverse ? high : low;
    int64_t index = bound.as.whole;
    if (index < 0) index += length;
    return index < low ? low : index > high ? high : index;
}

/* Visit UTF-8 boundaries in one direction only, even for reverse slices. */
static bool slice_text(VM *vm, const ZyText *text, int64_t length, ZyNumberSpan indices, ZyValue *out)
{
    uint64_t count = zy_span_length(indices);
    size_t capacity = count < text->length / 4 ? (size_t)count * 4 : text->length;
    char *bytes = capacity ? malloc(capacity) : NULL;
    if (capacity && !bytes) return collection_error(vm, ZY_COLL_OOM);
    size_t used = 0;
    size_t pos = indices.step < 0 ? text->length : 0;
    int64_t current = indices.step < 0 ? length : 0;
    uint64_t cursor = 0;
    int64_t index;
    while (zy_span_next(indices, &cursor, &index) == ZY_COLL_OK) {
        for (; current < index; current++) pos = next_char(text, pos);
        for (; current > index; current--) pos = previous_char(text, pos);
        size_t width = next_char(text, pos) - pos;
        memcpy(bytes + used, text->bytes + pos, width);
        used += width;
    }
    ZyValueStatus status = zy_text_new(vm->state.heap, bytes, used, out);
    free(bytes);
    return status == ZY_VAL_OK || zy_vm_value_error(vm, status);
}

static bool slice_sequence(VM *vm, ZyValue source, ZyNumberSpan indices, ZyValue *out)
{
    ZyObjectKind kind = zy_object_kind(source);
    bool fixed = kind == ZY_OBJ_TUPLE || kind == ZY_OBJ_VECTOR;
    void *data = zy_gc_collection_data(source.as.object);
    size_t count = (size_t)zy_span_length(indices);
    ZyValue *items = NULL;
    ZyGcObject *object = NULL;
    if (fixed) {
        if (count) {
            items = malloc(count * sizeof *items);
            if (!items) return collection_error(vm, ZY_COLL_OOM);
        }
    } else {
        object = zy_gc_value_list_new(vm->state.heap);
        if (!object) return collection_error(vm, ZY_COLL_OOM);
    }
    uint64_t cursor = 0;
    int64_t index;
    while (zy_span_next(indices, &cursor, &index) == ZY_COLL_OK) {
        const void *item;
        ZyCollStatus status = sequence_get(kind, data, (size_t)index, &item);
        if (status == ZY_COLL_OK) {
            if (fixed) items[cursor - 1] = *(const ZyValue *)item;
            else status = zy_list_append(zy_gc_collection_data(object), item);
        }
        if (status != ZY_COLL_OK) {
            free(items);
            return collection_error(vm, status);
        }
    }
    if (fixed) {
        object = kind == ZY_OBJ_TUPLE ? new_tuple(vm, items, count)
                      : new_vector(vm, items, count, zy_gc_vector_type(source.as.object));
        free(items);
        if (!object) return collection_error(vm, ZY_COLL_OOM);
    }
    *out = zy_from_object(object);
    return true;
}

static bool slice(VM *vm)
{
    ZyValue *args = vm->state.stack + vm->state.top - 4;
    ZyType type = zy_value_type(args[0]);
    if (type != ZY_TYPE_TEXT && type != ZY_TYPE_LIST && type != ZY_TYPE_TUPLE &&
        type != ZY_TYPE_VECTOR)
        return zy_vm_error(vm, ZY_ERROR_TYPE, "cannot slice %s", zy_type_name(type));
    for (size_t i = 1; i <= 3; i++)
        if (args[i].tag != ZY_VALUE_NIL && args[i].tag != ZY_VALUE_WHOLE)
            return zy_vm_error(vm, ZY_ERROR_TYPE, "slice bounds and step must be whole");
    int64_t step = args[3].tag == ZY_VALUE_NIL ? 1 : args[3].as.whole;
    if (!step) return zy_vm_error(vm, ZY_ERROR_VALUE, "slice step cannot be zero");
    uint64_t size;
    if (!length_of(vm, args[0], &size)) return false;
    if (size > INT64_MAX) return zy_vm_error(vm, ZY_ERROR_OVERFLOW, "slice length exceeds whole");
    int64_t length = (int64_t)size;
    ZyNumberSpan indices = {slice_bound(args[1], length, step < 0, true),
                            slice_bound(args[2], length, step < 0, false), step};
    if (type == ZY_TYPE_TEXT) {
        if (!slice_text(vm, zy_text_view(args[0]), length, indices, args)) return false;
    } else if (!slice_sequence(vm, args[0], indices, args)) return false;
    vm->state.top -= 3;
    return true;
}

static bool within(VM *vm)
{
    ZyValue *args = vm->state.stack + vm->state.top - 2;
    ZyValue source = args[1];
    bool found = false;
    ZyCollStatus status = ZY_COLL_OK;
    switch (zy_value_type(source)) {
    case ZY_TYPE_LIST:
        status = zy_list_contains(zy_gc_collection_data(source.as.object), args, &found);
        break;
    case ZY_TYPE_VECTOR:
    case ZY_TYPE_TUPLE: {
        void *data = zy_gc_collection_data(source.as.object);
        bool vector = zy_object_kind(source) == ZY_OBJ_VECTOR;
        ZyCollCursor cursor = {0};
        const void *item;
        while ((vector ? zy_vector_next(data, &cursor, &item)
                       : zy_tuple_next(data, &cursor, &item)) == ZY_COLL_OK) {
            status = zy_value_item_equal(item, args, NULL, &found);
            if (status != ZY_COLL_OK || found) break;
        }
        break;
    }
    case ZY_TYPE_MAP:
        status = zy_map_contains(zy_gc_collection_data(source.as.object), args, &found);
        break;
    case ZY_TYPE_SET:
        status = zy_set_contains(zy_gc_collection_data(source.as.object), args, &found);
        break;
    case ZY_TYPE_SPAN: {
        const ZySpanObject *range = zy_gc_data(source.as.object);
        ZyValue number;
        bool exact;
        if (args[0].tag != ZY_VALUE_OBJECT && zy_to_whole(args[0], &number) == ZY_VAL_OK &&
            zy_value_equal(args[0], number, &exact) == ZY_VAL_OK && exact)
            found = zy_span_contains(range->span, number.as.whole);
        break;
    }
    case ZY_TYPE_TEXT: {
        if (!zy_is_text(args[0])) return zy_vm_error(vm, ZY_ERROR_TYPE, "expected a text substring");
        const ZyText *text = zy_text_view(source), *part = zy_text_view(args[0]);
        for (size_t i = 0; i <= text->length && part->length <= text->length - i; i++) {
            if (!memcmp(text->bytes + i, part->bytes, part->length)) {
                found = true;
                break;
            }
        }
        break;
    }
    default: return zy_vm_error(vm, ZY_ERROR_TYPE, "within expects a collection or text");
    }
    if (status != ZY_COLL_OK) return collection_error(vm, status);
    args[0] = zy_logic(found);
    vm->state.top--;
    return true;
}

bool zy_vm_collection(VM *vm, ZyOpcode op, uint32_t argument)
{
    switch (op) {
    case ZY_BC_BUILD_LIST: case ZY_BC_BUILD_TUPLE: case ZY_BC_BUILD_SET: case ZY_BC_BUILD_MAP:
    case ZY_BC_BUILD_VECTOR:
        return build(vm, op, argument);
    case ZY_BC_CHECK_VECTOR: return check_vector(vm, (ZyType)argument);
    case ZY_BC_GET_INDEX: case ZY_BC_SET_INDEX: return subscript(vm, op == ZY_BC_SET_INDEX);
    case ZY_BC_SLICE: return slice(vm);
    case ZY_BC_WITHIN: return within(vm);
    default: return zy_exec_error(vm->error, vm->ip, "InternalError: unknown collection opcode");
    }
}
