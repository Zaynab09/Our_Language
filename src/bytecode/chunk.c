#include "zyron/bytecode.h"
#include "memory/gc.h"

#include <stdarg.h>
#include <stdlib.h>

const ZyBuiltinInfo zy_builtins[ZY_BUILTIN_COUNT] = {
#define ZY_BUILTIN(id, spelling, min, max) [ZY_BUILTIN_##id] = {{.name = spelling}, min, max},
#include "zyron/builtins.def"
#undef ZY_BUILTIN
};

const ZyOpcodeInfo zy_opcodes[256] = {
#define ZY_OP(name, byte, width, pops, pushes) \
    [byte] = {#name, width, pops, pushes, NULL, {0}},
#define ZY_BINARY_OP(name, byte, spelling) \
    [byte] = {#name, 0, 2, 1, spelling, {.binary = ZY_BINARY_##name}},
#define ZY_UNARY_OP(name, byte, spelling) \
    [byte] = {#name, 0, 1, 1, spelling, {.unary = ZY_UNARY_##name}},
#include "zyron/opcodes.def"
#undef ZY_OP
#undef ZY_BINARY_OP
#undef ZY_UNARY_OP
};

const char *zy_exec_value_message(ZyValueStatus status)
{
    switch (status) {
    case ZY_VAL_OOM: return "MemoryError: allocating value";
    case ZY_VAL_OVERFLOW: return "OverflowError: numeric overflow";
    case ZY_VAL_ZERO_DIVIDE: return "ZeroDivisionError: division by zero";
    case ZY_VAL_BAD_SHIFT: return "ValueError: shift outside 0..63";
    case ZY_VAL_BAD_TYPE: return "TypeError: incompatible types";
    case ZY_VAL_UNHASHABLE: return "TypeError: unhashable value";
    case ZY_VAL_TOO_DEEP: return "RecursionError: value nesting limit";
    case ZY_VAL_BAD_TEXT: return "ValueError: invalid UTF-8";
    case ZY_VAL_BAD_VALUE: return "ValueError: invalid value";
    case ZY_VAL_UNSUPPORTED: return "RuntimeError: unsupported value representation";
    case ZY_VAL_OK: return NULL;
    }
    return "RuntimeError: unknown value status";
}

bool zy_exec_error(ZyExecError *error, size_t offset, const char *format, ...)
{
    if (error) {
        va_list args;
        va_start(args, format);
        error->offset = offset;
        vsnprintf(error->message, sizeof error->message, format, args);
        va_end(args);
    }
    return false;
}

/* Keep text constants alive across collections, even between VM runs.
 * The pool can move while compiling, so only register its stable owner. */
static void trace_pool(const void *source, ZyVisit visit, void *context)
{
    const ZyBytecode *module = source;
    for (size_t i = 0; i < module->constant_count; i++) {
        ZyValue value = module->constants[i];
        if (value.tag == ZY_VALUE_OBJECT) visit(value.as.object, context);
    }
}

ZyBytecode *zy_bytecode_new(size_t count, ZyExecError *error)
{
    if (count == 0 || count > ZY_EXEC_MAX_CHUNKS) {
        zy_exec_error(error, 0, "BytecodeError: invalid function count");
        return NULL;
    }
    ZyBytecode *module = calloc(1, sizeof *module);
    if (module) {
        module->heap = zy_heap_create(zy_default_allocator());
        module->chunks = calloc(count, sizeof *module->chunks);
        if (module->heap && module->chunks &&
            zy_gc_add_source(module->heap, module, trace_pool)) {
            module->chunk_count = count;
            return module;
        }
        zy_bytecode_free(module);
    }
    zy_exec_error(error, 0, "MemoryError: creating bytecode module");
    return NULL;
}

void zy_bytecode_free(ZyBytecode *module)
{
    if (!module) return;
    zy_heap_destroy(module->heap);
    for (size_t i = 0; i < module->chunk_count; i++) {
        free((void *)module->chunks[i].fn.name);
        free(module->chunks[i].code);
    }
    free(module->chunks);
    for (size_t i = 0; i < module->export_count; i++) free(module->exports[i].name);
    free(module->exports);
    free(module->constants);
    free(module);
}

uint32_t zy_read_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void zy_write_u32(uint8_t *p, uint32_t n)
{
    for (unsigned i = 0; i < 4; i++) p[i] = (uint8_t)(n >> (8 * i));
}

bool zy_decode(const ZyChunk *chunk, size_t ip, ZyInstruction *ins)
{
    if (ip >= chunk->size) return false;
    uint8_t op = chunk->code[ip++];
    const ZyOpcodeInfo *info = &zy_opcodes[op];
    if (!info->name || info->width > chunk->size - ip) return false;
    ins->op = (ZyOpcode)op;
    ins->argument = info->width ? zy_read_u32(chunk->code + ip) : 0;
    ins->next = ip + info->width;
    return true;
}

bool zy_emit(ZyChunk *chunk, ZyOpcode op, uint32_t argument)
{
    if ((unsigned)op >= 256 || !zy_opcodes[op].name) return false;
    size_t width = zy_opcodes[op].width;
    if (chunk->size > ZY_EXEC_MAX_BYTES - 1 - width) return false;
    if (chunk->size + 1 + width > chunk->capacity) {
        size_t cap = chunk->capacity ? 2 * chunk->capacity : 64;
        if (cap > ZY_EXEC_MAX_BYTES) cap = ZY_EXEC_MAX_BYTES;
        uint8_t *code = realloc(chunk->code, cap);
        if (!code) return false;
        chunk->code = code;
        chunk->capacity = cap;
    }
    chunk->code[chunk->size++] = (uint8_t)op;
    if (width) {
        zy_write_u32(chunk->code + chunk->size, argument);
        chunk->size += width;
    }
    return true;
}
