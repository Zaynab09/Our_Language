#include "zyron/execution.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

static ZyBytecode *load(const uint8_t *bytes, size_t count, ZyExecError *error)
{
    FILE *file = tmpfile();
    assert(file && fwrite(bytes, 1, count, file) == count);
    rewind(file);
    ZyBytecode *result = zy_bytecode_read(file, error);
    fclose(file);
    return result;
}

static void reject(const uint8_t *bytes, size_t count)
{
    ZyExecError error = {0};
    assert(!load(bytes, count, &error));
    assert(error.message[0]);
}

static void rune_constants(void)
{
    const char source[] = "show('\xf4\x8f\xbf\xbf')\n"; /* U+10FFFF */
    ZyExecError error = {0};
    ZyBytecode *m = zy_compile_source(source, sizeof source - 1, &error);
    assert(m && m->constant_count == 1 && m->constants[0].tag == ZY_VALUE_RUNE);
    assert(m->constants[0].as.rune == 0x10ffff);
    FILE *file = tmpfile();
    assert(file && zy_bytecode_write(file, m, &error));
    rewind(file);
    uint8_t bytes[512];
    size_t n = fread(bytes, 1, sizeof bytes, file);
    assert(feof(file) && n > 53);
    fclose(file);
    /* The first constant follows the header and the pool count. */
    assert(!memcmp(bytes + 48, "\x06\xff\xff\x10\x00", 5));
    ZyBytecode *copy = load(bytes, n, &error);
    assert(copy && copy->constant_count == 1 && copy->constants[0].tag == ZY_VALUE_RUNE);
    assert(copy->constants[0].as.rune == 0x10ffff);
    zy_bytecode_free(copy);

    const uint32_t invalid[] = {0xd800, 0xdfff, 0x110000, UINT32_MAX};
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        m->constants[0] = zy_rune(invalid[i]);
        assert(!zy_validate(m, &error) && strstr(error.message, "invalid constant"));
        zy_write_u32(bytes + 49, invalid[i]);
        reject(bytes, n);
    }
    zy_bytecode_free(m);
}

int main(void)
{
    rune_constants();
    const char source[] = "func add(x, y):\n    give x + y\nshow(add(10, 20))\n";
    ZyExecError error = {0};
    ZyBytecode *module = zy_compile_source(source, sizeof source - 1, &error);
    assert(module && module->chunk_count == 2);

    /* Include values that cannot all be spelled as literals in the parser. */
    const size_t base = module->constant_count;
    const size_t count = base + 5;
    ZyValue *pool = realloc(module->constants, count * sizeof *pool);
    assert(pool);
    module->constants = pool;
    module->constant_count = module->constant_capacity = count;
    pool[base] = zy_nil();
    pool[base + 1] = zy_logic(true);
    pool[base + 2] = zy_whole(INT64_MIN);
    pool[base + 3] = zy_real(-0.0);
    assert(zy_text_new(module->heap, "a\0b", 3, &pool[base + 4]) == ZY_VAL_OK);

    FILE *file = tmpfile();
    assert(file && zy_bytecode_write(file, module, &error));
    zy_bytecode_free(module);
    rewind(file);
    uint8_t bytes[2048];
    size_t n = fread(bytes, 1, sizeof bytes, file);
    assert(feof(file) && n > 44 && n < sizeof bytes);
    fclose(file);
    assert(!memcmp(bytes, "ZYBC\0\1\0\3", 8));
    assert(!memcmp(bytes + 8, "CONS\x2c\0\0\0", 8));

    ZyBytecode *copy = load(bytes, n, &error);
    assert(copy && copy->constant_count == count && copy->chunk_count == 2);
    assert(copy->export_count == 1 && copy->exports[0].slot == 0);
    assert(!strcmp(copy->exports[0].name, "add"));
    assert(!strcmp(copy->chunks[1].fn.name, "add") && copy->chunks[1].fn.arity == 2);
    pool = copy->constants;
    assert(pool[base].tag == ZY_VALUE_NIL);
    assert(pool[base + 1].tag == ZY_VALUE_LOGIC && pool[base + 1].as.logic);
    assert(pool[base + 2].tag == ZY_VALUE_WHOLE && pool[base + 2].as.whole == INT64_MIN);
    /* Check the exact binary64 sign bit without signbit macro narrowing
     * the operand in some Windows headers. */
    const double negative_zero = -0.0;
    assert(pool[base + 3].tag == ZY_VALUE_REAL &&
           !memcmp(&pool[base + 3].as.real, &negative_zero, sizeof negative_zero));
    const ZyText *text = zy_text_view(pool[base + 4]);
    assert(text->length == 3 && !memcmp(text->bytes, "a\0b", 3));
    file = tmpfile();
    assert(file && zy_vm_run(copy, file, NULL, NULL, &error));
    rewind(file);
    char output[8];
    assert(fread(output, 1, sizeof output, file) == 3 && !memcmp(output, "30\n", 3));
    fclose(file);
    zy_bytecode_free(copy);

    for (size_t i = 0; i < n; i++) reject(bytes, i);
    bytes[n] = 0;
    reject(bytes, n + 1);

    const size_t func = zy_read_u32(bytes + 24);
    const size_t code = zy_read_u32(bytes + 36);
    assert(func > 44 + 29 && code > func + 24 && code < n);
    /* EXPT, count, slot, length and name. Never accept a missing or
     * out-of-range slot, oversized count or invalid identifier. */
    size_t exports = code - 19;
    assert(!memcmp(bytes + exports, "EXPT", 4));
    /* Header, directory, counts, tags, bool, lengths, UTF-8, function span,
       name, instruction. Only one field is corrupted at a time. */
    const size_t corrupt[] = {0, 4, 5, 6, 7, 8, 12, 19, 24, 36, 47, 48,
                              func - 27, func - 7, func - 3, func + 3,
                              func + 12, func + 19, func + 23, code,
                              exports, exports + 7, exports + 8, exports + 15, exports + 16};
    for (size_t i = 0; i < sizeof corrupt / sizeof *corrupt; i++) {
        size_t pos = corrupt[i];
        uint8_t saved = bytes[pos];
        bytes[pos] = 0xff;
        reject(bytes, n);
        bytes[pos] = saved;
    }
    /* Legacy FUNC ends right after the last chunk. Loading this file
     * must leave the original local bindings and instructions intact. */
    size_t tail = code - exports;
    memmove(bytes + exports, bytes + code, n - code);
    zy_write_u32(bytes + 28, (uint32_t)(exports - func));
    zy_write_u32(bytes + 36, (uint32_t)exports);
    copy = load(bytes, n - tail, &error);
    assert(copy && !copy->export_count && !copy->exports);
    file = tmpfile();
    assert(file && zy_vm_run(copy, file, NULL, NULL, &error));
    rewind(file);
    assert(fread(output, 1, sizeof output, file) == 3 && !memcmp(output, "30\n", 3));
    fclose(file);
    zy_bytecode_free(copy);
    return 0;
}
