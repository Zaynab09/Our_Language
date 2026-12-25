#include "collections/sequence.h"

#include <stdlib.h>

#include "internal.h"

struct ZyList {
    ZyItemType type;
    unsigned char *data;
    size_t length, capacity;
    uint64_t version;
    /* One spare item: holds an argument while the buffer moves under it. */
    unsigned char spare[];
};

/* Tuple and vector: header and items in one block; data points into it. */
typedef struct {
    ZyItemType type;
    size_t length;
    unsigned char *data;
} Fixed;

struct ZyTuple { Fixed fixed; };
struct ZyVector { Fixed fixed; };

#define ITEMS_OFFSET \
    ((sizeof(Fixed) + _Alignof(max_align_t) - 1) / _Alignof(max_align_t) * _Alignof(max_align_t))

static ZyCollStatus next_item(const unsigned char *data, size_t length, size_t size,
                              uint64_t version, ZyCollCursor *cursor, const void **out) {
    ZyCollStatus status = zy_cursor_check(cursor, version);
    if (status != ZY_COLL_OK) return status;
    if (cursor->position >= length) return ZY_COLL_DONE;
    *out = data + cursor->position++ * size;
    return ZY_COLL_OK;
}

static ZyCollStatus items_equal(const ZyItemType *type, const unsigned char *a, size_t a_length,
                                const ZyItemType *other, const unsigned char *b, size_t b_length,
                                void *context, bool *out) {
    /* As for map and set: with another hash, equal tuples could hash differently. */
    if (type->equal == NULL || type->size != other->size || type->equal != other->equal
        || type->hash != other->hash)
        return ZY_COLL_BAD_ARGUMENT;
    bool same = a_length == b_length;
    for (size_t i = 0; same && i < a_length; i++) {
        ZyCollStatus status = type->equal(a + i * type->size, b + i * type->size, context, &same);
        if (status != ZY_COLL_OK) return status;
    }
    *out = same;
    return ZY_COLL_OK;
}

/* ---- list ---- */

ZyCollStatus zy_list_new(ZyItemType type, ZyList **out) {
    if (out == NULL) return ZY_COLL_BAD_ARGUMENT;
    *out = NULL;
    if (type.size == 0) return ZY_COLL_BAD_ARGUMENT;
    if (type.size > SIZE_MAX - sizeof(ZyList)) return ZY_COLL_OOM;
    ZyList *list = calloc(1, sizeof *list + type.size);
    if (list == NULL) return ZY_COLL_OOM;
    list->type = type;
    *out = list;
    return ZY_COLL_OK;
}

void zy_list_free(ZyList *list) {
    if (list == NULL) return;
    free(list->data);
    free(list);
}

size_t zy_list_length(const ZyList *list) { return list == NULL ? 0 : list->length; }
size_t zy_list_capacity(const ZyList *list) { return list == NULL ? 0 : list->capacity; }

static ZyCollStatus grow(ZyList *list) {
    size_t max = SIZE_MAX / list->type.size;
    if (list->capacity >= max) return ZY_COLL_OOM;
    size_t capacity = list->capacity == 0 ? 4
                    : list->capacity > max / 2 ? max : list->capacity * 2;
    if (capacity > max) capacity = max;
    unsigned char *data = realloc(list->data, capacity * list->type.size);
    if (data == NULL) return ZY_COLL_OOM;
    list->data = data;
    list->capacity = capacity;
    return ZY_COLL_OK;
}

ZyCollStatus zy_list_insert(ZyList *list, size_t index, const void *item) {
    if (list == NULL || item == NULL) return ZY_COLL_BAD_ARGUMENT;
    if (index > list->length) return ZY_COLL_INDEX;
    size_t size = list->type.size;
    memcpy(list->spare, item, size);
    if (list->length == list->capacity) {
        ZyCollStatus status = grow(list);
        if (status != ZY_COLL_OK) return status;
    }
    unsigned char *at = list->data + index * size;
    memmove(at + size, at, (list->length - index) * size);
    memcpy(at, list->spare, size);
    list->length++;
    list->version++;
    return ZY_COLL_OK;
}

ZyCollStatus zy_list_append(ZyList *list, const void *item) {
    return zy_list_insert(list, zy_list_length(list), item);
}

ZyCollStatus zy_list_get(const ZyList *list, size_t index, const void **out) {
    if (list == NULL || out == NULL) return ZY_COLL_BAD_ARGUMENT;
    if (index >= list->length) return ZY_COLL_INDEX;
    *out = list->data + index * list->type.size;
    return ZY_COLL_OK;
}

ZyCollStatus zy_list_set(ZyList *list, size_t index, const void *item) {
    if (list == NULL || item == NULL) return ZY_COLL_BAD_ARGUMENT;
    if (index >= list->length) return ZY_COLL_INDEX;
    memmove(list->data + index * list->type.size, item, list->type.size);
    return ZY_COLL_OK;
}

ZyCollStatus zy_list_remove(ZyList *list, size_t index, void *removed) {
    if (list == NULL) return ZY_COLL_BAD_ARGUMENT;
    if (index >= list->length) return ZY_COLL_INDEX;
    size_t size = list->type.size;
    unsigned char *at = list->data + index * size;
    memcpy(list->spare, at, size);
    memmove(at, at + size, (list->length - index - 1) * size);
    list->length--;
    list->version++;
    /* Written last so that the shift cannot overwrite it. */
    if (removed != NULL) memcpy(removed, list->spare, size);
    return ZY_COLL_OK;
}

ZyCollStatus zy_list_contains(const ZyList *list, const void *item, bool *out) {
    if (list == NULL || item == NULL || out == NULL || list->type.equal == NULL)
        return ZY_COLL_BAD_ARGUMENT;
    bool found = false;
    for (size_t i = 0; i < list->length && !found; i++) {
        ZyCollStatus status = list->type.equal(list->data + i * list->type.size, item,
                                               NULL, &found);
        if (status != ZY_COLL_OK) return status;
    }
    *out = found;
    return ZY_COLL_OK;
}

ZyCollStatus zy_list_equal(const ZyList *a, const ZyList *b, void *context, bool *out) {
    if (a == NULL || b == NULL || out == NULL) return ZY_COLL_BAD_ARGUMENT;
    return items_equal(&a->type, a->data, a->length, &b->type, b->data, b->length, context, out);
}

ZyCollStatus zy_list_next(const ZyList *list, ZyCollCursor *cursor, const void **out) {
    if (list == NULL || cursor == NULL || out == NULL) return ZY_COLL_BAD_ARGUMENT;
    return next_item(list->data, list->length, list->type.size, list->version, cursor, out);
}

/* ---- tuple and vector ---- */

static ZyCollStatus fixed_new(ZyItemType type, const void *items, size_t count, void **out) {
    if (type.size == 0 || (items == NULL && count != 0)) return ZY_COLL_BAD_ARGUMENT;
    if (count > (SIZE_MAX - ITEMS_OFFSET) / type.size) return ZY_COLL_OOM;
    Fixed *fixed = malloc(ITEMS_OFFSET + count * type.size);
    if (fixed == NULL) return ZY_COLL_OOM;
    fixed->type = type;
    fixed->length = count;
    fixed->data = (unsigned char *)fixed + ITEMS_OFFSET;
    if (count != 0) memcpy(fixed->data, items, count * type.size);
    *out = fixed;
    return ZY_COLL_OK;
}

static ZyCollStatus fixed_get(const Fixed *fixed, size_t index, const void **out) {
    if (index >= fixed->length) return ZY_COLL_INDEX;
    *out = fixed->data + index * fixed->type.size;
    return ZY_COLL_OK;
}

static ZyCollStatus fixed_equal(const Fixed *a, const Fixed *b, void *context, bool *out) {
    return items_equal(&a->type, a->data, a->length, &b->type, b->data, b->length, context, out);
}

ZyCollStatus zy_tuple_new(ZyItemType type, const void *items, size_t count, ZyTuple **out) {
    if (out == NULL) return ZY_COLL_BAD_ARGUMENT;
    void *block = NULL;
    ZyCollStatus status = fixed_new(type, items, count, &block);
    *out = block;
    return status;
}

void zy_tuple_free(ZyTuple *tuple) { free(tuple); }
size_t zy_tuple_length(const ZyTuple *tuple) { return tuple == NULL ? 0 : tuple->fixed.length; }

ZyCollStatus zy_tuple_get(const ZyTuple *tuple, size_t index, const void **out) {
    if (tuple == NULL || out == NULL) return ZY_COLL_BAD_ARGUMENT;
    return fixed_get(&tuple->fixed, index, out);
}

ZyCollStatus zy_tuple_equal(const ZyTuple *a, const ZyTuple *b, void *context, bool *out) {
    if (a == NULL || b == NULL || out == NULL) return ZY_COLL_BAD_ARGUMENT;
    return fixed_equal(&a->fixed, &b->fixed, context, out);
}

ZyCollStatus zy_tuple_hash(const ZyTuple *tuple, void *context, uint64_t *out) {
    if (tuple == NULL || out == NULL) return ZY_COLL_BAD_ARGUMENT;
    const Fixed *fixed = &tuple->fixed;
    if (fixed->type.hash == NULL) return ZY_COLL_UNHASHABLE;
    uint64_t hash = zy_mix((uint64_t)fixed->length + 1);
    for (size_t i = 0; i < fixed->length; i++) {
        uint64_t item;
        ZyCollStatus status = fixed->type.hash(fixed->data + i * fixed->type.size, context, &item);
        if (status != ZY_COLL_OK) return status;
        hash = zy_mix(hash * UINT64_C(0x100000001b3) + item);
    }
    *out = hash;
    return ZY_COLL_OK;
}

ZyCollStatus zy_tuple_next(const ZyTuple *tuple, ZyCollCursor *cursor, const void **out) {
    if (tuple == NULL || cursor == NULL || out == NULL) return ZY_COLL_BAD_ARGUMENT;
    const Fixed *f = &tuple->fixed;
    return next_item(f->data, f->length, f->type.size, 0, cursor, out);
}

ZyCollStatus zy_vector_new(ZyItemType type, const void *items, size_t count, ZyVector **out) {
    if (out == NULL) return ZY_COLL_BAD_ARGUMENT;
    void *block = NULL;
    ZyCollStatus status = fixed_new(type, items, count, &block);
    *out = block;
    return status;
}

void zy_vector_free(ZyVector *vector) { free(vector); }
size_t zy_vector_length(const ZyVector *vector) {
    return vector == NULL ? 0 : vector->fixed.length;
}

ZyCollStatus zy_vector_get(const ZyVector *vector, size_t index, const void **out) {
    if (vector == NULL || out == NULL) return ZY_COLL_BAD_ARGUMENT;
    return fixed_get(&vector->fixed, index, out);
}

ZyCollStatus zy_vector_set(ZyVector *vector, size_t index, const void *item) {
    if (vector == NULL || item == NULL) return ZY_COLL_BAD_ARGUMENT;
    Fixed *f = &vector->fixed;
    if (index >= f->length) return ZY_COLL_INDEX;
    memmove(f->data + index * f->type.size, item, f->type.size);
    return ZY_COLL_OK;
}

ZyCollStatus zy_vector_equal(const ZyVector *a, const ZyVector *b, void *context, bool *out) {
    if (a == NULL || b == NULL || out == NULL) return ZY_COLL_BAD_ARGUMENT;
    return fixed_equal(&a->fixed, &b->fixed, context, out);
}

ZyCollStatus zy_vector_next(const ZyVector *vector, ZyCollCursor *cursor, const void **out) {
    if (vector == NULL || cursor == NULL || out == NULL) return ZY_COLL_BAD_ARGUMENT;
    const Fixed *f = &vector->fixed;
    return next_item(f->data, f->length, f->type.size, 0, cursor, out);
}
