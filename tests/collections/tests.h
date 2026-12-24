#ifndef ZY_COLLECTIONS_TESTS_H
#define ZY_COLLECTIONS_TESTS_H

#include <string.h>

#include "collections/sequence.h"
#include "collections/span.h"
#include "collections/table.h"
#include "support/check.h"

static inline bool int_equal(const void *a, const void *b) {
    return *(const int *)a == *(const int *)b;
}
/* Negative numbers are unhashable. */
static inline bool int_hash(const void *item, uint64_t *out) {
    int value = *(const int *)item;
    if (value < 0) return false;
    *out = (uint64_t)value;
    return true;
}
static inline bool same_hash(const void *item, uint64_t *out) {
    (void)item;
    *out = 7;
    return true;
}

static const ZyItemType INT_TYPE = {sizeof(int), int_equal, int_hash};
static const ZyItemType COLLIDING = {sizeof(int), int_equal, same_hash};

void test_sequences(void);
void test_tables(void);
void test_spans(void);

#endif
