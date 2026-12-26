#include "collections/table.h"

#include <stdlib.h>

#include "internal.h"

/*
 * Compact hash table: `entries` is dense and in insertion order, `index` is an
 * open-addressed array of entry number + 1 (0 = empty). A removed entry stays
 * in place as a tombstone until the next rebuild; its index slot keeps pointing
 * at it until an insertion on the same probe path takes the slot over.
 * Non-empty slots <= used <= capacity < index_size, so probing always
 * reaches an empty slot.
 */
typedef struct {
    uint64_t hash; /* already mixed */
    bool live;
} Header;

#define ALIGNMENT _Alignof(max_align_t)
#define KEY_OFFSET ((sizeof(Header) + ALIGNMENT - 1) / ALIGNMENT * ALIGNMENT)
#define MIN_INDEX 8

typedef struct {
    ZyItemType key;
    size_t value_size; /* 0 for sets */
    size_t value_offset, stride;
    unsigned char *entries;
    size_t *index;
    size_t index_size, capacity, used, length;
    size_t first; /* every entry before this one is dead */
    uint64_t version;
} Table;

struct ZyMap { Table table; };
struct ZySet { Table table; };

static bool round_up(size_t size, size_t *out) {
    if (size > SIZE_MAX - (ALIGNMENT - 1)) return false;
    *out = (size + ALIGNMENT - 1) / ALIGNMENT * ALIGNMENT;
    return true;
}

static ZyCollStatus table_new(ZyItemType key, size_t value_size, void **out) {
    if (key.size == 0 || key.equal == NULL || key.hash == NULL) return ZY_COLL_BAD_ARGUMENT;
    size_t keys, values;
    if (!round_up(key.size, &keys) || !round_up(value_size, &values)
        || keys > SIZE_MAX - KEY_OFFSET || values > SIZE_MAX - KEY_OFFSET - keys)
        return ZY_COLL_OOM;
    Table *table = calloc(1, sizeof *table);
    if (table == NULL) return ZY_COLL_OOM;
    table->key = key;
    table->value_size = value_size;
    table->value_offset = KEY_OFFSET + keys;
    table->stride = KEY_OFFSET + keys + values;
    *out = table;
    return ZY_COLL_OK;
}

static void table_free(Table *table) {
    free(table->entries);
    free(table->index);
    free(table);
}

static unsigned char *entry_at(const Table *table, size_t n) {
    return table->entries + n * table->stride;
}

static Header *header_at(const Table *table, size_t n) {
    return (Header *)(void *)entry_at(table, n);
}

/* *found is the live entry holding key, or NULL. hash is already mixed. */
static ZyCollStatus find(const Table *table, const void *key, uint64_t hash, void *context,
                         unsigned char **found) {
    *found = NULL;
    if (table->index_size == 0) return ZY_COLL_OK;
    size_t mask = table->index_size - 1;
    for (size_t slot = (size_t)hash & mask; table->index[slot] != 0; slot = (slot + 1) & mask) {
        size_t n = table->index[slot] - 1;
        const Header *header = header_at(table, n);
        if (!header->live || header->hash != hash) continue;
        bool same;
        ZyCollStatus status = table->key.equal(entry_at(table, n) + KEY_OFFSET, key,
                                               context, &same);
        if (status != ZY_COLL_OK) return status;
        if (same) {
            *found = entry_at(table, n);
            break;
        }
    }
    return ZY_COLL_OK;
}

static ZyCollStatus lookup(const Table *table, const void *key, uint64_t *hash,
                           unsigned char **found) {
    uint64_t raw;
    ZyCollStatus status = table->key.hash(key, NULL, &raw);
    if (status != ZY_COLL_OK) return status;
    *hash = zy_mix(raw);
    return find(table, key, *hash, NULL, found);
}

/* Takes the first slot on the probe path that no live entry owns. Reusing dead
 * slots keeps one key that is removed and added again from growing a cluster. */
static void place(Table *table, uint64_t hash, size_t n) {
    size_t mask = table->index_size - 1;
    size_t slot = (size_t)hash & mask;
    while (table->index[slot] != 0 && header_at(table, table->index[slot] - 1)->live)
        slot = (slot + 1) & mask;
    table->index[slot] = n + 1;
}

/* Writes the next entry; the caller has made room. */
static void push(Table *table, uint64_t hash, const void *key, const void *value) {
    unsigned char *entry = entry_at(table, table->used);
    Header *header = header_at(table, table->used);
    header->hash = hash;
    header->live = true;
    memcpy(entry + KEY_OFFSET, key, table->key.size);
    if (table->value_size != 0) memcpy(entry + table->value_offset, value, table->value_size);
    place(table, hash, table->used);
    table->used++;
    table->length++;
}

/*
 * Moves the live entries into new arrays with room for `extra` more, and
 * appends key/value when extra is 1. The old arrays are freed last, so key and
 * value may point into them. On failure nothing changes.
 */
static bool rebuild(Table *table, size_t extra, uint64_t hash,
                    const void *key, const void *value) {
    if (table->length > SIZE_MAX / 2 - 1) return false;
    size_t need = (table->length + extra) * 2;
    size_t index_size = MIN_INDEX;
    while (index_size / 3 * 2 < need) {
        if (index_size > SIZE_MAX / 2) return false;
        index_size *= 2;
    }
    size_t capacity = index_size / 3 * 2;
    if (capacity > SIZE_MAX / table->stride) return false;

    Table next = *table;
    next.index = calloc(index_size, sizeof *next.index);
    if (next.index == NULL) return false;
    next.entries = malloc(capacity * table->stride);
    if (next.entries == NULL) {
        free(next.index);
        return false;
    }
    next.index_size = index_size;
    next.capacity = capacity;
    next.used = 0;
    next.first = 0;
    for (size_t i = 0; i < table->used; i++) {
        if (!header_at(table, i)->live) continue;
        memcpy(entry_at(&next, next.used), entry_at(table, i), table->stride);
        place(&next, header_at(table, i)->hash, next.used);
        next.used++;
    }
    if (extra != 0) push(&next, hash, key, value);
    free(table->entries);
    free(table->index);
    *table = next;
    return true;
}

static ZyCollStatus table_put(Table *table, const void *key, const void *value, bool *added) {
    uint64_t hash;
    unsigned char *entry;
    ZyCollStatus status = lookup(table, key, &hash, &entry);
    if (status != ZY_COLL_OK) return status;
    if (entry != NULL) {
        if (table->value_size != 0)
            memmove(entry + table->value_offset, value, table->value_size);
        *added = false;
        return ZY_COLL_OK;
    }
    if (table->used < table->capacity)
        push(table, hash, key, value);
    else if (!rebuild(table, 1, hash, key, value))
        return ZY_COLL_OOM;
    table->version++;
    *added = true;
    return ZY_COLL_OK;
}

static ZyCollStatus table_remove(Table *table, const void *key, void *removed) {
    uint64_t hash;
    unsigned char *entry;
    ZyCollStatus status = lookup(table, key, &hash, &entry);
    if (status != ZY_COLL_OK) return status;
    if (entry == NULL) return ZY_COLL_NO_KEY;
    if (removed != NULL) memmove(removed, entry + table->value_offset, table->value_size);
    ((Header *)(void *)entry)->live = false;
    table->length--;
    table->version++;
    /* Keeps "take the first item, remove it" from rescanning dead entries. */
    while (table->first < table->used && !header_at(table, table->first)->live)
        table->first++;
    /* Give memory back. If that cannot be allocated, the removal still holds. */
    if (table->index_size > MIN_INDEX && table->length < table->capacity / 8)
        (void)rebuild(table, 0, 0, NULL, NULL);
    return ZY_COLL_OK;
}

static ZyCollStatus table_contains(const Table *table, const void *key, bool *out) {
    uint64_t hash;
    unsigned char *entry;
    ZyCollStatus status = lookup(table, key, &hash, &entry);
    if (status == ZY_COLL_OK) *out = entry != NULL;
    return status;
}

static ZyCollStatus table_next(const Table *table, ZyCollCursor *cursor,
                               const unsigned char **out) {
    ZyCollStatus status = zy_cursor_check(cursor, table->version);
    if (status != ZY_COLL_OK) return status;
    if (cursor->position < table->first) cursor->position = table->first;
    while (cursor->position < table->used) {
        size_t n = cursor->position++;
        if (header_at(table, n)->live) {
            *out = entry_at(table, n);
            return ZY_COLL_OK;
        }
    }
    return ZY_COLL_DONE;
}

/* value_equal is NULL for sets. */
static ZyCollStatus table_equal(const Table *a, const Table *b, ZyItemEqual value_equal,
                                void *context, bool *out) {
    if (a->key.size != b->key.size || a->key.equal != b->key.equal
        || a->key.hash != b->key.hash || a->value_size != b->value_size)
        return ZY_COLL_BAD_ARGUMENT;
    bool same = a->length == b->length;
    for (size_t i = a->first; same && i < a->used; i++) {
        const Header *header = header_at(a, i);
        if (!header->live) continue;
        const unsigned char *entry = entry_at(a, i);
        unsigned char *other;
        ZyCollStatus status = find(b, entry + KEY_OFFSET, header->hash, context, &other);
        if (status != ZY_COLL_OK) return status;
        same = other != NULL;
        if (!same || value_equal == NULL) continue;
        status = value_equal(entry + a->value_offset, other + b->value_offset, context, &same);
        if (status != ZY_COLL_OK) return status;
    }
    *out = same;
    return ZY_COLL_OK;
}

/* ---- map ---- */

ZyCollStatus zy_map_new(ZyItemType key, size_t value_size, ZyMap **out) {
    if (out == NULL) return ZY_COLL_BAD_ARGUMENT;
    *out = NULL;
    if (value_size == 0) return ZY_COLL_BAD_ARGUMENT;
    void *table = NULL;
    ZyCollStatus status = table_new(key, value_size, &table);
    *out = table;
    return status;
}

void zy_map_free(ZyMap *map) {
    if (map != NULL) table_free(&map->table);
}

size_t zy_map_length(const ZyMap *map) { return map == NULL ? 0 : map->table.length; }

ZyCollStatus zy_map_set(ZyMap *map, const void *key, const void *value) {
    if (map == NULL || key == NULL || value == NULL) return ZY_COLL_BAD_ARGUMENT;
    bool added;
    return table_put(&map->table, key, value, &added);
}

ZyCollStatus zy_map_get(const ZyMap *map, const void *key, const void **value) {
    if (map == NULL || key == NULL || value == NULL) return ZY_COLL_BAD_ARGUMENT;
    uint64_t hash;
    unsigned char *entry;
    ZyCollStatus status = lookup(&map->table, key, &hash, &entry);
    if (status != ZY_COLL_OK) return status;
    if (entry == NULL) return ZY_COLL_NO_KEY;
    *value = entry + map->table.value_offset;
    return ZY_COLL_OK;
}

ZyCollStatus zy_map_contains(const ZyMap *map, const void *key, bool *out) {
    if (map == NULL || key == NULL || out == NULL) return ZY_COLL_BAD_ARGUMENT;
    return table_contains(&map->table, key, out);
}

ZyCollStatus zy_map_remove(ZyMap *map, const void *key, void *removed) {
    if (map == NULL || key == NULL) return ZY_COLL_BAD_ARGUMENT;
    return table_remove(&map->table, key, removed);
}

ZyCollStatus zy_map_equal(const ZyMap *a, const ZyMap *b, ZyItemEqual value_equal,
                          void *context, bool *out) {
    if (a == NULL || b == NULL || value_equal == NULL || out == NULL) return ZY_COLL_BAD_ARGUMENT;
    return table_equal(&a->table, &b->table, value_equal, context, out);
}

ZyCollStatus zy_map_next(const ZyMap *map, ZyCollCursor *cursor,
                         const void **key, const void **value) {
    if (map == NULL || cursor == NULL) return ZY_COLL_BAD_ARGUMENT;
    const unsigned char *entry;
    ZyCollStatus status = table_next(&map->table, cursor, &entry);
    if (status != ZY_COLL_OK) return status;
    if (key != NULL) *key = entry + KEY_OFFSET;
    if (value != NULL) *value = entry + map->table.value_offset;
    return ZY_COLL_OK;
}

/* ---- set ---- */

ZyCollStatus zy_set_new(ZyItemType type, ZySet **out) {
    if (out == NULL) return ZY_COLL_BAD_ARGUMENT;
    void *table = NULL;
    ZyCollStatus status = table_new(type, 0, &table);
    *out = table;
    return status;
}

void zy_set_free(ZySet *set) {
    if (set != NULL) table_free(&set->table);
}

size_t zy_set_length(const ZySet *set) { return set == NULL ? 0 : set->table.length; }

ZyCollStatus zy_set_add(ZySet *set, const void *item, bool *added) {
    if (set == NULL || item == NULL) return ZY_COLL_BAD_ARGUMENT;
    bool fresh;
    ZyCollStatus status = table_put(&set->table, item, NULL, &fresh);
    if (status == ZY_COLL_OK && added != NULL) *added = fresh;
    return status;
}

ZyCollStatus zy_set_contains(const ZySet *set, const void *item, bool *out) {
    if (set == NULL || item == NULL || out == NULL) return ZY_COLL_BAD_ARGUMENT;
    return table_contains(&set->table, item, out);
}

ZyCollStatus zy_set_remove(ZySet *set, const void *item) {
    if (set == NULL || item == NULL) return ZY_COLL_BAD_ARGUMENT;
    return table_remove(&set->table, item, NULL);
}

ZyCollStatus zy_set_equal(const ZySet *a, const ZySet *b, void *context, bool *out) {
    if (a == NULL || b == NULL || out == NULL) return ZY_COLL_BAD_ARGUMENT;
    return table_equal(&a->table, &b->table, NULL, context, out);
}

ZyCollStatus zy_set_next(const ZySet *set, ZyCollCursor *cursor, const void **out) {
    if (set == NULL || cursor == NULL || out == NULL) return ZY_COLL_BAD_ARGUMENT;
    const unsigned char *entry;
    ZyCollStatus status = table_next(&set->table, cursor, &entry);
    if (status == ZY_COLL_OK) *out = entry + KEY_OFFSET;
    return status;
}
