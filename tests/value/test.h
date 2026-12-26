#ifndef ZY_VALUE_TEST_H
#define ZY_VALUE_TEST_H

#include "zyron/text.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Active in every build type, unlike assert. */
#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);     \
            exit(1);                                                            \
        }                                                                       \
    } while (0)

extern ZyHeap *heap;

ZyValue text(const char *bytes);
ZyValue object(ZyObjectKind kind);
bool shows(ZyValue value, const char *expected);

void test_value(void);
void test_operations(void);
void test_text(void);
void test_type(void);
void test_conversion(void);
void test_collection(void);

#endif
