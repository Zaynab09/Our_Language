#ifndef ZY_TEST_CHECK_H
#define ZY_TEST_CHECK_H

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

/* Stays active in release builds. */
#define ZY_CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

/* The next `allowed` malloc/calloc/realloc calls succeed, later ones fail. */
void zy_test_fail_after(size_t allowed);
void zy_test_fail_never(void);
/* Call first in main: some systems (Windows) allocate before main starts. */
void zy_test_start(void);
/* Blocks allocated since zy_test_start and not yet freed. */
size_t zy_test_live_blocks(void);

#endif
