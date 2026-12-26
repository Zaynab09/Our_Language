/* Proves that the build really uses C17 and that assert() works in tests,
 * including Release builds, where NDEBUG would remove it. */
#include <assert.h>
#include <stdio.h>

#if !defined(__STDC_VERSION__) || __STDC_VERSION__ < 201710L
#error "ZYRON must be compiled as C17"
#endif

int main(void)
{
    int checked = 0;
    assert((checked = 1) == 1);
    if (!checked) {
        fputs("assert() is disabled in tests\n", stderr);
        return 1;
    }
    printf("toolchain: C standard %ld, assert is active\n", __STDC_VERSION__);
    return 0;
}
