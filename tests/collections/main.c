#include "tests.h"

int main(void) {
    zy_test_start();
    test_sequences();
    test_tables();
    test_spans();
    test_equality();
    ZY_CHECK(zy_test_live_blocks() == 0);
    puts("collections: ok");
    return 0;
}
