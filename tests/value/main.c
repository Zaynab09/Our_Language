#include "test.h"

ZyHeap *heap;

ZyValue text(const char *bytes)
{
    ZyValue value;
    CHECK(zy_text_new(heap, bytes, strlen(bytes), &value) == ZY_VAL_OK);
    return value;
}

ZyValue object(ZyObjectKind kind)
{
    ZyGcObject *created = zy_heap_alloc(heap, sizeof(ZyObject), NULL, NULL);
    CHECK(created != NULL);
    ((ZyObject *)zy_gc_data(created))->kind = kind;
    return zy_from_object(created);
}

bool shows(ZyValue value, const char *expected)
{
    ZyValue shown;
    CHECK(zy_value_to_text(heap, value, &shown) == ZY_VAL_OK);
    const ZyText *view = zy_text_view(shown);
    return view->length == strlen(expected) && memcmp(view->bytes, expected, view->length) == 0;
}

int main(void)
{
    heap = zy_heap_create(zy_default_allocator());
    CHECK(heap != NULL);
    test_value();
    test_operations();
    test_text();
    test_type();
    test_conversion();
    test_collection();
    zy_heap_destroy(heap);
    puts("value: 6 test groups passed");
    return 0;
}
