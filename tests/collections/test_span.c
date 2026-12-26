#include "tests.h"

static ZyNumberSpan make(int64_t start, int64_t end, int64_t step) {
    ZyNumberSpan span;
    ZY_CHECK(zy_span_new(start, end, step, &span) == ZY_COLL_OK);
    return span;
}

static int64_t at(ZyNumberSpan span, uint64_t index) {
    int64_t value = 0;
    ZY_CHECK(zy_span_get(span, index, &value) == ZY_COLL_OK);
    return value;
}

/* All small spans against a plain loop. */
static void small(void) {
    for (int start = -6; start <= 6; start++)
        for (int end = -6; end <= 6; end++)
            for (int step = -5; step <= 5; step++) {
                if (step == 0) continue;
                ZyNumberSpan span = make(start, end, step);
                uint64_t index = 0, count = 0;
                bool member[13] = {false};
                int64_t got = 0;
                for (int v = start; step > 0 ? v < end : v > end; v += step) {
                    ZY_CHECK(at(span, count) == v);
                    ZY_CHECK(zy_span_next(span, &index, &got) == ZY_COLL_OK && got == v);
                    member[v + 6] = true;
                    count++;
                }
                ZY_CHECK(zy_span_length(span) == count);
                ZY_CHECK(zy_span_next(span, &index, &got) == ZY_COLL_DONE);
                ZY_CHECK(zy_span_next(span, &index, &got) == ZY_COLL_DONE && index == count);
                ZY_CHECK(zy_span_get(span, count, &got) == ZY_COLL_INDEX);
                for (int v = -6; v <= 6; v++)
                    ZY_CHECK(zy_span_contains(span, v) == member[v + 6]);
            }
}

static void extremes(void) {
    ZyNumberSpan all = make(INT64_MIN, INT64_MAX, 1);
    ZY_CHECK(zy_span_length(all) == UINT64_MAX);
    ZY_CHECK(at(all, 0) == INT64_MIN && at(all, UINT64_MAX - 1) == INT64_MAX - 1);
    ZY_CHECK(zy_span_contains(all, INT64_MIN) && !zy_span_contains(all, INT64_MAX));
    int64_t out = 3;
    ZY_CHECK(zy_span_get(all, UINT64_MAX, &out) == ZY_COLL_INDEX && out == 3);

    ZyNumberSpan down = make(INT64_MAX, INT64_MIN, -1);
    ZY_CHECK(zy_span_length(down) == UINT64_MAX);
    ZY_CHECK(at(down, UINT64_MAX - 1) == INT64_MIN + 1);
    ZY_CHECK(zy_span_contains(down, INT64_MAX) && !zy_span_contains(down, INT64_MIN));

    ZyNumberSpan leap = make(INT64_MAX, INT64_MIN, INT64_MIN);
    ZY_CHECK(zy_span_length(leap) == 2);
    ZY_CHECK(at(leap, 0) == INT64_MAX && at(leap, 1) == -1);
    ZY_CHECK(zy_span_contains(leap, -1) && !zy_span_contains(leap, 0));

    ZyNumberSpan one = make(0, INT64_MIN, INT64_MIN);
    ZY_CHECK(zy_span_length(one) == 1 && at(one, 0) == 0);
    ZY_CHECK(!zy_span_contains(one, INT64_MIN));
    ZY_CHECK(zy_span_length(make(INT64_MIN, INT64_MAX, INT64_MIN)) == 0);
    ZY_CHECK(zy_span_length(make(INT64_MIN, INT64_MAX, INT64_MAX)) == 3);
    ZY_CHECK(at(make(INT64_MIN, INT64_MAX, INT64_MAX), 2) == INT64_MAX - 1);
    ZY_CHECK(zy_span_contains(make(-1, INT64_MIN, -1), INT64_MIN + 1));

    ZyNumberSpan span = make(1, 2, 3);
    ZY_CHECK(zy_span_new(0, 1, 0, &span) == ZY_COLL_BAD_ARGUMENT && span.step == 3);
    ZY_CHECK(zy_span_new(0, 1, 1, NULL) == ZY_COLL_BAD_ARGUMENT);
    ZY_CHECK(zy_span_get(span, 0, NULL) == ZY_COLL_BAD_ARGUMENT);
    uint64_t index = 0;
    ZY_CHECK(zy_span_next(span, NULL, &out) == ZY_COLL_BAD_ARGUMENT);
    ZY_CHECK(zy_span_next(span, &index, NULL) == ZY_COLL_BAD_ARGUMENT);
}

void test_spans(void) {
    small();
    extremes();
    ZY_CHECK(zy_test_live_blocks() == 0);
}
