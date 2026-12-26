#include "generator.h"

#include <assert.h>
#include <limits.h>
#include <stdio.h>

#ifdef NDEBUG
#error "Generator tests require active assertions"
#endif

/* Two yield sites: first an empty item, then successive digit sums.
 * The frame's fields survive each return from the C function. */
typedef enum { PREFIX, READ_DIGIT, AFTER_SUM } SumPosition;
typedef struct {
    SumPosition position;
    const char *digits;
    int sum;
    unsigned calls;
    ZyGenerator *owner;
} SumFrame;

static ZyIterResult zy_sum_step(void *context)
{
    SumFrame *frame = context;
    assert(frame->owner->state == ZY_GEN_RUNNING);
    frame->calls++;

    /* An accidental nested next is rejected without closing the outer call. */
    assert(zy_generator_next(frame->owner).status == ZY_ITER_ERROR);
    assert(frame->owner->state == ZY_GEN_RUNNING);

    switch (frame->position) {
    case PREFIX:
        frame->position = READ_DIGIT;
        return zy_generator_emit(NULL);
    case AFTER_SUM:
        frame->digits++;
        break;
    case READ_DIGIT:
        break;
    }

    char digit = *frame->digits;
    if (digit == '\0') {
        return (ZyIterResult){ZY_ITER_DONE, NULL};
    }
    if (digit < '0' || digit > '9') {
        return (ZyIterResult){ZY_ITER_ERROR, NULL};
    }
    int value = digit - '0';
    if (frame->sum > INT_MAX - value) {
        return (ZyIterResult){ZY_ITER_ERROR, NULL};
    }
    frame->sum += value;
    frame->position = AFTER_SUM;
    return zy_generator_emit(&frame->sum);
}

static int zy_next_sum(ZyGenerator *generator)
{
    ZyIterResult result = zy_generator_next(generator);
    assert(result.status == ZY_ITER_OK && result.item);
    assert(generator->state == ZY_GEN_SUSPENDED);
    return *(const int *)result.item;
}

static void zy_test_resume(void)
{
    SumFrame a = {.digits = "23"}, b = {.digits = "7x"};
    ZyGenerator first = zy_generator_create(zy_sum_step, &a);
    ZyGenerator second = zy_generator_create(zy_sum_step, &b);
    a.owner = &first;
    b.owner = &second;
    assert(first.state == ZY_GEN_CREATED && a.calls == 0);
    ZyIterResult prefix = zy_generator_next(&first);
    assert(prefix.status == ZY_ITER_OK && !prefix.item);
    assert(first.state == ZY_GEN_SUSPENDED && a.position == READ_DIGIT);
    assert(a.sum == 0 && a.calls == 1);
    assert(zy_next_sum(&first) == 2);
    assert(*a.digits == '2' && a.calls == 2);

    assert(zy_generator_next(&second).status == ZY_ITER_OK);
    assert(zy_next_sum(&second) == 7);
    assert(zy_next_sum(&first) == 5);
    assert(zy_generator_next(&second).status == ZY_ITER_ERROR);
    assert(second.state == ZY_GEN_CLOSED && b.calls == 3);
    assert(zy_generator_next(&second).status == ZY_ITER_ERROR && b.calls == 3);

    assert(zy_generator_next(&first).status == ZY_ITER_DONE);
    assert(first.state == ZY_GEN_CLOSED && a.calls == 4);
    assert(zy_generator_next(&first).status == ZY_ITER_DONE && a.calls == 4);
}

static void zy_test_first_step(const char *digits, ZyIterStatus expected)
{
    SumFrame frame = {.position = READ_DIGIT, .digits = digits};
    ZyGenerator generator = zy_generator_create(zy_sum_step, &frame);
    frame.owner = &generator;
    assert(generator.state == ZY_GEN_CREATED);
    ZyIterResult result = zy_generator_next(&generator);
    assert(result.status == expected && !result.item);
    assert(generator.state == ZY_GEN_CLOSED);
    assert(zy_generator_next(&generator).status == expected && frame.calls == 1);
}

int main(void)
{
    zy_test_resume();
    zy_test_first_step("", ZY_ITER_DONE);
    zy_test_first_step("?", ZY_ITER_ERROR);
    ZyGenerator invalid = zy_generator_create(NULL, NULL);
    assert(invalid.state == ZY_GEN_CLOSED);
    assert(zy_generator_next(&invalid).status == ZY_ITER_ERROR);
    ZyGenerator missing_step = {.state = ZY_GEN_SUSPENDED};
    assert(zy_generator_next(&missing_step).status == ZY_ITER_ERROR);
    assert(missing_step.state == ZY_GEN_CLOSED);
    assert(zy_generator_next(NULL).status == ZY_ITER_ERROR);
    puts("OK: lazy create, running guard, emit, resume, independent frames, completion and error");
    return 0;
}
