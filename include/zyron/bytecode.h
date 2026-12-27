#ifndef ZYRON_BYTECODE_H
#define ZYRON_BYTECODE_H

#include "zyron/execution.h"
#include "zyron/operations.h"

typedef enum {
#define ZY_OP(name, byte, width, pops, pushes) ZY_BC_##name = byte,
#define ZY_BINARY_OP(name, byte, spelling) ZY_OP(name, byte, 0, 2, 1)
#define ZY_UNARY_OP(name, byte, spelling) ZY_OP(name, byte, 0, 1, 1)
#include "zyron/opcodes.def"
#undef ZY_OP
#undef ZY_BINARY_OP
#undef ZY_UNARY_OP
} ZyOpcode;

typedef enum {
#define ZY_BUILTIN(id, spelling, min, max) ZY_BUILTIN_##id,
#include "zyron/builtins.def"
#undef ZY_BUILTIN
    ZY_BUILTIN_COUNT
} ZyBuiltin;

typedef struct {
    ZyFunction fn;
    size_t minimum, maximum;
} ZyBuiltinInfo;

extern const ZyBuiltinInfo zy_builtins[ZY_BUILTIN_COUNT];

enum { ZY_CLASS_BASE = 1, ZY_CLASS_META = 2, ZY_CLASS_SHIFT = 2 };

enum { ZY_VECTOR_SHIFT = 8 };
_Static_assert(ZY_TYPE_TASK <= UINT8_MAX, "vector element type must fit in one byte");

static inline ZyType zy_vector_element(uint32_t argument)
{
    return (ZyType)(argument & UINT8_MAX);
}

static inline uint32_t zy_vector_count(uint32_t argument)
{
    return argument >> ZY_VECTOR_SHIFT;
}

static inline size_t zy_class_operands(uint32_t argument)
{
    return 2u * (argument >> ZY_CLASS_SHIFT) + ((argument & ZY_CLASS_BASE) != 0) +
           ((argument & ZY_CLASS_META) != 0);
}

/* Both source literals and serialized rune constants must be Unicode scalars. */
static inline bool zy_exec_valid_rune(uint32_t value)
{
    return value <= 0x10ffff && (value < 0xd800 || value > 0xdfff);
}

typedef struct {
    const char *name;
    uint8_t width, pops, pushes;
    const char *spelling; /* NULL except for arithmetic/comparisons */
    union { ZyBinary binary; ZyUnary unary; } operation;
} ZyOpcodeInfo;

extern const ZyOpcodeInfo zy_opcodes[256];

/* Shared by literal conversion and runtime operations. */
const char *zy_exec_value_message(ZyValueStatus status);

typedef struct {
    ZyOpcode op;
    uint32_t argument;
    size_t next;
} ZyInstruction;

bool zy_decode(const ZyChunk *chunk, size_t ip, ZyInstruction *instruction);
bool zy_emit(ZyChunk *chunk, ZyOpcode op, uint32_t argument);

#endif
