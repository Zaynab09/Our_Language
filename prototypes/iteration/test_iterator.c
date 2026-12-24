#include "iterator.h"

#include <assert.h>
#include <stdio.h>
#include <stdint.h>

#ifdef NDEBUG
#error "Iterator tests require active assertions"
#endif

/* A borrowed C array, including an empty slot. No ZYRON collection required. */
typedef struct {
    const void *const *items;
    size_t length;
    size_t *reads;
} ArrayView;

static ZyIterResult zy_read_slot(const void *source, size_t index)
{
    const ArrayView *view = source;
    (*view->reads)++;
    if (index >= view->length) {
        return (ZyIterResult){ZY_ITER_DONE, NULL};
    }
    return (ZyIterResult){ZY_ITER_OK, view->items[index]};
}

/* A second real source: decode decimal digits until end of string or bad input. */
static ZyIterResult zy_read_digit(const void *source, size_t index)
{
    static const int digits[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
    const char *text = source;
    char ch = text[index];
    if (ch == '\0') {
        return (ZyIterResult){ZY_ITER_DONE, NULL};
    }
    if (ch < '0' || ch > '9') {
        return (ZyIterResult){ZY_ITER_ERROR, NULL};
    }
    return (ZyIterResult){ZY_ITER_OK, &digits[ch - '0']};
}

static void zy_test_traversal(void)
{
    const int first = 10, last = 30;
    const void *items[] = {&first, NULL, &last};
    size_t reads = 0;
    ArrayView view = {items, 3, &reads};
    ZyIterable iterable = {&view, zy_read_slot};
    ZyIterator a = zy_iter(iterable);
    ZyIterator b = zy_iter(iterable);
    assert(a.state == ZY_ITER_ACTIVE && reads == 0);
    ZyIterResult r = zy_next(&a);
    assert(r.status == ZY_ITER_OK && r.item == &first);
    r = zy_next(&a);
    assert(r.status == ZY_ITER_OK && r.item == NULL);
    r = zy_next(&b);
    assert(r.status == ZY_ITER_OK && r.item == &first);
    r = zy_next(&a);
    assert(r.status == ZY_ITER_OK && r.item == &last);
    assert(zy_next(&a).status == ZY_ITER_DONE);
    assert(a.state == ZY_ITER_EXHAUSTED && a.index == 3);
    assert(zy_next(&a).status == ZY_ITER_DONE && reads == 5);
}

static void zy_test_error(void)
{
    char text[] = "4x";
    ZyIterator cursor = zy_iter((ZyIterable){text, zy_read_digit});
    ZyIterResult r = zy_next(&cursor);
    assert(r.status == ZY_ITER_OK && *(const int *)r.item == 4);
    assert(zy_next(&cursor).status == ZY_ITER_ERROR);
    assert(cursor.state == ZY_ITER_FAILED && cursor.index == 1);
    text[1] = '2';
    assert(zy_next(&cursor).status == ZY_ITER_ERROR);
}

int main(void)
{
    zy_test_traversal();
    zy_test_error();
    ZyIterator empty = zy_iter((ZyIterable){"", zy_read_digit});
    assert(zy_next(&empty).status == ZY_ITER_DONE);
    assert(zy_next(&empty).status == ZY_ITER_DONE);
    ZyIterator invalid = zy_iter((ZyIterable){0});
    assert(zy_next(&invalid).status == ZY_ITER_ERROR);
    assert(zy_next(NULL).status == ZY_ITER_ERROR);
    ZyIterator no_reader = {.state = ZY_ITER_ACTIVE};
    assert(zy_next(&no_reader).status == ZY_ITER_ERROR);
    assert(no_reader.state == ZY_ITER_FAILED);
    ZyIterator bad_state = {.state = (ZyIteratorState)77};
    assert(zy_next(&bad_state).status == ZY_ITER_ERROR);
    assert(bad_state.state == ZY_ITER_FAILED);

    size_t reads = 0;
    ArrayView max_view = {NULL, SIZE_MAX, &reads};
    ZyIterator at_end = zy_iter((ZyIterable){&max_view, zy_read_slot});
    at_end.index = SIZE_MAX;
    assert(zy_next(&at_end).status == ZY_ITER_DONE);
    assert(at_end.index == SIZE_MAX);
    puts("OK: traversal, independent cursors, empty item, exhaustion, source error, invalid cursor");
    return 0;
}
