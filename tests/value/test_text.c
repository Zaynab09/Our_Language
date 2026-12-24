#include "test.h"
#include "zyron/operations.h"

#include "memory/gc.h"

#include <math.h>

static bool valid(const char *bytes, size_t length)
{
    ZyValue out;
    ZyValueStatus status = zy_text_new(heap, bytes, length, &out);
    CHECK(status == ZY_VAL_OK || status == ZY_VAL_BAD_TEXT);
    return status == ZY_VAL_OK;
}

static void *no_memory(void *context, size_t bytes)
{
    size_t *left = context;
    if (*left == 0) {
        return NULL;
    }
    --*left;
    return malloc(bytes);
}

static void release(void *context, void *pointer)
{
    (void)context;
    free(pointer);
}

static void test_failures(void)
{
    size_t left = SIZE_MAX;
    ZyHeap *small = zy_heap_create((ZyAllocator){&left, no_memory, release});
    CHECK(small != NULL);
    left = 0;
    ZyValue out = zy_whole(77);
    CHECK(zy_text_new(small, "a", 1, &out) == ZY_VAL_OOM);
    CHECK(zy_text_concat(small, text("a"), text("b"), &out) == ZY_VAL_OOM);
    CHECK(zy_value_to_text(small, zy_whole(1), &out) == ZY_VAL_OOM);
    CHECK(zy_value_identical(out, zy_whole(77)));
    zy_heap_destroy(small);
}

static void test_collection(void)
{
    ZyHeap *own = zy_heap_create(zy_default_allocator());
    ZyValue kept;
    ZyValue lost;
    CHECK(own != NULL && zy_text_new(own, "kept", 4, &kept) == ZY_VAL_OK);
    CHECK(zy_gc_add_root(own, &kept.as.object));
    CHECK(zy_text_new(own, "lost", 4, &lost) == ZY_VAL_OK);
    size_t reclaimed;
    CHECK(zy_gc_collect(own, &reclaimed) && reclaimed == 1);
    CHECK(shows(kept, "kept"));
    zy_heap_destroy(own);
}

void test_text(void)
{
    /* The first end-to-end program: x = 10 + 20, show(x). */
    ZyValue sum;
    CHECK(zy_value_binary(heap, ZY_BINARY_ADD, zy_whole(10), zy_whole(20), &sum) == ZY_VAL_OK);
    CHECK(shows(sum, "30"));

    CHECK(shows(zy_nil(), "nil") && shows(zy_logic(true), "true"));
    CHECK(shows(zy_logic(false), "false") && shows(zy_octet(255), "255"));
    CHECK(shows(zy_whole(INT64_MIN), "-9223372036854775808"));
    CHECK(shows(zy_real(5.0), "5.0") && shows(zy_real(0.1), "0.1"));
    CHECK(shows(zy_real(100.0), "100.0") && shows(zy_real(-0.0), "-0.0"));
    CHECK(shows(zy_real(0.1 + 0.2), "0.30000000000000004"));
    CHECK(shows(zy_real(0.0001), "0.0001") && shows(zy_real(0.00001), "1e-05"));
    CHECK(shows(zy_real(1e15), "1000000000000000.0") && shows(zy_real(1e16), "1e+16"));
    CHECK(shows(zy_real(1.7976931348623157e308), "1.7976931348623157e+308"));
    CHECK(shows(zy_real(NAN), "nan") && shows(zy_real(-INFINITY), "-inf"));
    CHECK(shows(zy_rune('Z'), "Z") && shows(zy_rune(0x44F), "\xD1\x8F"));
    CHECK(shows(zy_rune(0x20AC), "\xE2\x82\xAC") && shows(zy_rune(0x1F600), "\xF0\x9F\x98\x80"));
    CHECK(shows(object(ZY_OBJ_CALLABLE), "<callable>"));

    ZyValue out;
    ZyValue word = text("ZYRON");
    CHECK(zy_value_to_text(heap, word, &out) == ZY_VAL_OK && zy_value_identical(word, out));
    CHECK(zy_value_to_text(heap, zy_rune(0), &out) == ZY_VAL_OK);
    CHECK(zy_text_view(out)->length == 1 && zy_text_view(out)->bytes[0] == '\0');
    CHECK(zy_value_to_text(heap, zy_rune(0xD800), &out) == ZY_VAL_BAD_TEXT);
    CHECK(zy_value_to_text(heap, object(ZY_OBJ_LIST), &out) == ZY_VAL_UNSUPPORTED);

    CHECK(zy_text_concat(heap, word, text("!"), &out) == ZY_VAL_OK && shows(out, "ZYRON!"));
    CHECK(zy_text_concat(heap, text(""), text(""), &out) == ZY_VAL_OK && shows(out, ""));
    CHECK(zy_text_concat(heap, word, zy_nil(), &out) == ZY_VAL_BAD_TYPE);

    CHECK(valid(NULL, 0) && valid("a\0b", 3) && valid("\xF4\x8F\xBF\xBF", 4));
    CHECK(!valid("\x80", 1) && !valid("\xC0\x80", 2) && !valid("\xE0\x80\x80", 3));
    CHECK(!valid("\xED\xA0\x80", 3) && !valid("\xF4\x90\x80\x80", 4));
    CHECK(!valid("\xE2\x82", 2) && !valid("\xD1z", 2) && !valid("\xFF", 1));

    test_failures();
    test_collection();
}
