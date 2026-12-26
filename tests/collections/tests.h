#ifndef ZY_COLLECTIONS_TESTS_H
#define ZY_COLLECTIONS_TESTS_H

#include <string.h>

#include "collections/sequence.h"
#include "collections/span.h"
#include "collections/table.h"
#include "support/check.h"

static inline ZyCollStatus int_equal(const void *a, const void *b, void *context, bool *out) {
    (void)context;
    *out = *(const int *)a == *(const int *)b;
    return ZY_COLL_OK;
}
/* Negative numbers are unhashable. */
static inline ZyCollStatus int_hash(const void *item, void *context, uint64_t *out) {
    (void)context;
    int value = *(const int *)item;
    if (value < 0) return ZY_COLL_UNHASHABLE;
    *out = (uint64_t)value;
    return ZY_COLL_OK;
}
static inline ZyCollStatus same_hash(const void *item, void *context, uint64_t *out) {
    (void)context;
    (void)item;
    *out = 7;
    return ZY_COLL_OK;
}

static const ZyItemType INT_TYPE = {sizeof(int), int_equal, int_hash};
static const ZyItemType COLLIDING = {sizeof(int), int_equal, same_hash};

void test_sequences(void);
void test_tables(void);
void test_spans(void);
void test_equality(void);

#endif
