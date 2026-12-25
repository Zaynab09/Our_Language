#include "support/check.h"

#include <stdbool.h>

void *__real_malloc(size_t size);
void *__real_calloc(size_t count, size_t size);
void *__real_realloc(void *ptr, size_t size);
void __real_free(void *ptr);
void *__wrap_malloc(size_t size);
void *__wrap_calloc(size_t count, size_t size);
void *__wrap_realloc(void *ptr, size_t size);
void __wrap_free(void *ptr);

static bool limited;
static size_t remaining;
static size_t live;
static size_t baseline;

void zy_test_fail_after(size_t allowed) { limited = true; remaining = allowed; }
void zy_test_fail_never(void) { limited = false; }
void zy_test_start(void) { baseline = live; }
size_t zy_test_live_blocks(void) { return live - baseline; }

static bool refuse(void) {
    if (!limited) return false;
    if (remaining == 0) return true;
    remaining--;
    return false;
}

void *__wrap_malloc(size_t size) {
    void *ptr = refuse() ? NULL : __real_malloc(size);
    if (ptr != NULL) live++;
    return ptr;
}

void *__wrap_calloc(size_t count, size_t size) {
    void *ptr = refuse() ? NULL : __real_calloc(count, size);
    if (ptr != NULL) live++;
    return ptr;
}

void *__wrap_realloc(void *old, size_t size) {
    bool fresh = old == NULL; /* old is invalid after a successful realloc */
    void *ptr = refuse() ? NULL : __real_realloc(old, size);
    if (ptr != NULL && fresh) live++;
    return ptr;
}

void __wrap_free(void *ptr) {
    if (ptr != NULL) live--;
    __real_free(ptr);
}
