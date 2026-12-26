#include "zyron/execution.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* The byte stream has its own tags, independent of the runtime's enum values. */
enum { NIL = 0, LOGIC = 1, WHOLE = 2, REAL = 3, TEXT = 4, OCTET = 5, RUNE = 6 };
enum { CONS, FUNC, CODE, SECTION_COUNT };
enum { HEADER_SIZE = 8 + 12 * SECTION_COUNT };
enum { FUNCTION_FIELDS = 5 * 4 }; /* arity, locals, code offset, code size, name size */
static const uint8_t prefix[] = {'Z', 'Y', 'B', 'C', 0, 1, 0, SECTION_COUNT};
static const char sections[][5] = {"CONS", "FUNC", "CODE"};

_Static_assert(sizeof(double) == 8 && DBL_MANT_DIG == 53 && DBL_MAX_EXP == 1024,
               "ZYBC real constants require binary64");

typedef struct {
    uint8_t *bytes;
    size_t size, capacity;
} Buffer;

static bool append(Buffer *b, const void *bytes, size_t n)
{
    if (n > ZY_EXEC_MAX_BYTES - b->size) return false;
    if (b->size + n > b->capacity) {
        size_t cap = b->capacity ? b->capacity * 2 : 256;
        if (cap < b->size + n) cap = b->size + n;
        if (cap > ZY_EXEC_MAX_BYTES) cap = ZY_EXEC_MAX_BYTES;
        uint8_t *next = realloc(b->bytes, cap);
        if (!next) return false;
        b->bytes = next;
        b->capacity = cap;
    }
    memcpy(b->bytes + b->size, bytes, n);
    b->size += n;
    return true;
}

static bool put32(Buffer *b, size_t n)
{
    if (n > UINT32_MAX) return false;
    uint8_t bytes[4];
    zy_write_u32(bytes, (uint32_t)n);
    return append(b, bytes, sizeof bytes);
}

static bool encode_value(Buffer *b, ZyValue v)
{
    uint64_t bits;
    switch (v.tag) {
    case ZY_VALUE_NIL:
        return append(b, (uint8_t[]){NIL}, 1);
    case ZY_VALUE_LOGIC:
        return append(b, (uint8_t[]){LOGIC, v.as.logic}, 2);
    case ZY_VALUE_OCTET:
        return append(b, (uint8_t[]){OCTET, v.as.octet}, 2);
    case ZY_VALUE_RUNE:
        return append(b, (uint8_t[]){RUNE}, 1) && put32(b, v.as.rune);
    case ZY_VALUE_OBJECT: {
        if (!zy_is_text(v)) return false;
        const ZyText *text = zy_text_view(v);
        return append(b, (uint8_t[]){TEXT}, 1) && put32(b, text->length) &&
               append(b, text->bytes, text->length);
    }
    case ZY_VALUE_WHOLE:
        bits = (uint64_t)v.as.whole;
        break;
    case ZY_VALUE_REAL:
        if (!isfinite(v.as.real)) return false;
        memcpy(&bits, &v.as.real, sizeof bits);
        break;
    default:
        return false;
    }
    uint8_t tag = v.tag == ZY_VALUE_WHOLE ? WHOLE : REAL;
    return append(b, &tag, 1) && put32(b, (uint32_t)bits) && put32(b, (uint32_t)(bits >> 32));
}

static bool encode(Buffer *b, const ZyBytecode *m)
{
    uint8_t header[HEADER_SIZE] = {0};
    size_t starts[SECTION_COUNT + 1] = {HEADER_SIZE};
    if (!append(b, header, sizeof header) || !put32(b, m->constant_count)) return false;
    for (size_t i = 0; i < m->constant_count; i++) {
        if (!encode_value(b, m->constants[i])) return false;
    }
    starts[FUNC] = b->size;
    if (!put32(b, m->chunk_count)) return false;
    size_t offset = 0;
    for (size_t i = 0; i < m->chunk_count; i++) {
        const ZyChunk *c = &m->chunks[i];
        if (!c->fn.name || !*c->fn.name || c->fn.handler_count ||
            c->size > ZY_EXEC_MAX_BYTES - offset) return false;
        size_t n = strlen(c->fn.name);
        if (!put32(b, c->fn.arity) || !put32(b, c->fn.local_count) ||
            !put32(b, offset) || !put32(b, c->size) || !put32(b, n) ||
            !append(b, c->fn.name, n)) return false;
        offset += c->size;
    }
    /* Old FUNC sections end after the chunk records. New modules can
     * carry a sorted name-to-slot table without changing their code. */
    if (m->export_count) {
        if (!append(b, "EXPT", 4) || !put32(b, m->export_count)) return false;
        for (size_t i = 0; i < m->export_count; i++) {
            const ZyExport *entry = &m->exports[i];
            size_t length = strlen(entry->name);
            if (!put32(b, entry->slot) || !put32(b, length) || !append(b, entry->name, length))
                return false;
        }
    }
    starts[CODE] = b->size;
    for (size_t i = 0; i < m->chunk_count; i++) {
        if (!append(b, m->chunks[i].code, m->chunks[i].size)) return false;
    }
    starts[SECTION_COUNT] = b->size;
    memcpy(b->bytes, prefix, sizeof prefix);
    for (size_t i = 0; i < SECTION_COUNT; i++) {
        uint8_t *entry = b->bytes + sizeof prefix + 12 * i;
        memcpy(entry, sections[i], 4);
        zy_write_u32(entry + 4, (uint32_t)starts[i]);
        zy_write_u32(entry + 8, (uint32_t)(starts[i + 1] - starts[i]));
    }
    return true;
}

bool zy_bytecode_write(FILE *out, ZyBytecode *module, ZyExecError *error)
{
    if (!out) return zy_exec_error(error, 0, "BytecodeError: missing output");
    if (!zy_validate(module, error)) return false;
    Buffer b = {0};
    bool ok = encode(&b, module);
    if (!ok) {
        zy_exec_error(error, b.size, "BytecodeError: unsupported or oversized module, or out of memory");
    } else if (fwrite(b.bytes, 1, b.size, out) != b.size || fflush(out) != 0) {
        ok = zy_exec_error(error, 0, "BytecodeError: write failed");
    }
    free(b.bytes);
    return ok;
}

/* A cursor never crosses a section boundary, even when lengths are forged. */
typedef struct {
    const uint8_t *p;
    size_t left;
} Cursor;

static const uint8_t *take(Cursor *c, size_t n)
{
    if (n > c->left) return NULL;
    const uint8_t *p = c->p;
    c->p += n;
    c->left -= n;
    return p;
}

static bool decode_value(Cursor *c, ZyHeap *heap, ZyValue *v)
{
    const uint8_t *tag = take(c, 1);
    if (!tag) return false;
    const uint8_t *p;
    switch (*tag) {
    case NIL:
        *v = zy_nil();
        return true;
    case LOGIC:
        p = take(c, 1);
        if (!p || *p > 1) return false;
        *v = zy_logic(*p != 0);
        return true;
    case OCTET:
        p = take(c, 1);
        if (!p) return false;
        *v = zy_octet(*p);
        return true;
    case RUNE:
        p = take(c, 4);
        if (!p) return false;
        *v = zy_rune(zy_read_u32(p));
        return true; /* zy_validate checks the scalar before returning the module. */
    case WHOLE:
    case REAL: {
        p = take(c, 8);
        if (!p) return false;
        uint64_t bits = zy_read_u32(p) | ((uint64_t)zy_read_u32(p + 4) << 32);
        if (*tag == WHOLE) {
            /* Avoid implementation-defined unsigned-to-signed overflow. */
            *v = zy_whole(bits <= INT64_MAX ? (int64_t)bits : -1 - (int64_t)~bits);
        } else {
            double number;
            memcpy(&number, &bits, sizeof number);
            if (!isfinite(number)) return false;
            *v = zy_real(number);
        }
        return true;
    }
    case TEXT: {
        p = take(c, 4);
        if (!p) return false;
        size_t n = zy_read_u32(p);
        p = take(c, n);
        return p && zy_text_new(heap, (const char *)p, n, v) == ZY_VAL_OK;
    }
    default:
        return false;
    }
}

static bool decode_chunk(Cursor *functions, Cursor *code, size_t offset, ZyChunk *chunk)
{
    const uint8_t *record = take(functions, FUNCTION_FIELDS);
    if (!record || zy_read_u32(record + 8) != offset) return false;
    chunk->fn.arity = zy_read_u32(record);
    chunk->fn.local_count = zy_read_u32(record + 4);
    size_t size = zy_read_u32(record + 12);
    size_t n = zy_read_u32(record + 16);
    const uint8_t *name = take(functions, n);
    const uint8_t *bytes = take(code, size);
    if (!name || !n || memchr(name, 0, n) || !bytes || !size ||
        chunk->fn.local_count > ZY_EXEC_MAX_SLOTS ||
        chunk->fn.arity > chunk->fn.local_count) return false;
    char *copy = malloc(n + 1);
    if (!copy) return false;
    memcpy(copy, name, n);
    copy[n] = '\0';
    chunk->fn.name = copy;
    chunk->code = malloc(size);
    if (!chunk->code) return false;
    memcpy(chunk->code, bytes, size);
    chunk->capacity = chunk->size = size;
    return true;
}

static bool decode_exports(Cursor *func, ZyBytecode *module)
{
    const uint8_t *header = take(func, 8);
    if (!header || memcmp(header, "EXPT", 4)) return false;
    size_t count = zy_read_u32(header + 4);
    if (!count || count >= ZY_EXEC_MAX_SLOTS || count > module->chunks[0].fn.local_count ||
        count > func->left / 9) return false;
    module->exports = calloc(count, sizeof *module->exports);
    if (!module->exports) return false;
    for (size_t i = 0; i < count; i++) {
        const uint8_t *record = take(func, 8);
        if (!record) return false;
        size_t length = zy_read_u32(record + 4);
        const uint8_t *name = take(func, length);
        if (!name || !length || memchr(name, 0, length)) return false;
        char *copy = malloc(length + 1);
        if (!copy) return false;
        memcpy(copy, name, length);
        copy[length] = '\0';
        module->exports[module->export_count++] = (ZyExport){copy, zy_read_u32(record)};
    }
    return true;
}

static ZyBytecode *decode(Cursor cons, Cursor func, Cursor code, ZyExecError *error)
{
    const uint8_t *start = cons.p;
    if (cons.left < 4 || func.left < 4) {
        zy_exec_error(error, HEADER_SIZE, "BytecodeError: truncated table");
        return NULL;
    }
    size_t n = zy_read_u32(take(&cons, 4));
    size_t chunks = zy_read_u32(take(&func, 4));
    if (n > ZY_EXEC_MAX_CONSTANTS || n > cons.left ||
        !chunks || chunks > ZY_EXEC_MAX_CHUNKS ||
        chunks > func.left / (FUNCTION_FIELDS + 1) || chunks > code.left) {
        zy_exec_error(error, HEADER_SIZE, "BytecodeError: invalid table counts");
        return NULL;
    }
    ZyBytecode *m = zy_bytecode_new(chunks, error);
    if (!m) return NULL;
    if (n) {
        m->constants = calloc(n, sizeof *m->constants);
        if (!m->constants) {
            zy_exec_error(error, 0, "MemoryError: constant pool");
            goto fail;
        }
        m->constant_capacity = n;
    }
    for (size_t i = 0; i < n; i++) {
        size_t offset = HEADER_SIZE + (size_t)(cons.p - start);
        if (!decode_value(&cons, m->heap, &m->constants[i])) {
            zy_exec_error(error, offset, "BytecodeError: invalid constant %zu", i);
            goto fail;
        }
        m->constant_count++;
    }
    size_t code_size = code.left;
    for (size_t i = 0; i < m->chunk_count; i++) {
        size_t offset = HEADER_SIZE + (size_t)(func.p - start);
        if (!decode_chunk(&func, &code, code_size - code.left, &m->chunks[i])) {
            zy_exec_error(error, offset, "BytecodeError: invalid function %zu", i);
            goto fail;
        }
    }
    if (func.left && !decode_exports(&func, m)) {
        zy_exec_error(error, 0, "BytecodeError: invalid export table");
        goto fail;
    }
    if (cons.left || func.left || code.left) {
        zy_exec_error(error, 0, "BytecodeError: unused section bytes");
        goto fail;
    }
    if (zy_validate(m, error)) return m;
fail:
    zy_bytecode_free(m);
    return NULL;
}

ZyBytecode *zy_bytecode_read(FILE *in, ZyExecError *error)
{
    uint8_t header[HEADER_SIZE];
    if (!in || fread(header, 1, sizeof header, in) != sizeof header ||
        memcmp(header, prefix, sizeof prefix)) {
        zy_exec_error(error, 0, "BytecodeError: invalid ZYBC header or unsupported version");
        return NULL;
    }
    size_t total = HEADER_SIZE;
    Cursor parts[SECTION_COUNT];
    for (size_t i = 0; i < SECTION_COUNT; i++) {
        size_t pos = sizeof prefix + 12 * i;
        const uint8_t *entry = header + pos;
        size_t size = zy_read_u32(entry + 8);
        if (memcmp(entry, sections[i], 4) || zy_read_u32(entry + 4) != total ||
            size == 0 || size > ZY_EXEC_MAX_BYTES - total) {
            zy_exec_error(error, pos, "BytecodeError: invalid %s section", sections[i]);
            return NULL;
        }
        parts[i].left = size;
        total += size;
    }
    size_t length = total - HEADER_SIZE;
    uint8_t *bytes = malloc(length);
    if (!bytes) {
        zy_exec_error(error, 0, "MemoryError: bytecode buffer");
        return NULL;
    }
    ZyBytecode *m = NULL;
    if (fread(bytes, 1, length, in) != length || fgetc(in) != EOF || ferror(in)) {
        zy_exec_error(error, HEADER_SIZE, "BytecodeError: truncated file, trailing bytes or read error");
    } else {
        parts[CONS].p = bytes;
        parts[FUNC].p = bytes + parts[CONS].left;
        parts[CODE].p = parts[FUNC].p + parts[FUNC].left;
        m = decode(parts[CONS], parts[FUNC], parts[CODE], error);
    }
    free(bytes);
    return m;
}
