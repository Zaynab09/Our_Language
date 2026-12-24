#include "tests.h"

int main(void) {
    test_sequences();
    test_tables();
    test_spans();
    ZY_CHECK(zy_test_live_blocks() == 0);
    puts("collections: ok");
    return 0;
}
