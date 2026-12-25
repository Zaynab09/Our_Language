#include "zyron/bytecode.h"

#include <math.h>
#include <stdlib.h>

static bool valid_constant(ZyValue value)
{
    switch (value.tag) {
    case ZY_VALUE_NIL:
    case ZY_VALUE_WHOLE:
    case ZY_VALUE_OCTET:
    case ZY_VALUE_LOGIC:
        return true;
    case ZY_VALUE_REAL:
        return isfinite(value.as.real);
    case ZY_VALUE_OBJECT:
        return value.as.object && zy_is_text(value);
    default:
        return false;
    }
}

/* IMPORT takes a single module identifier, never a path or a C string prefix. */
static bool module_name(ZyValue value)
{
    if (!zy_is_text(value)) return false;
    const ZyText *text = zy_text_view(value);
    for (size_t i = 0; i < text->length; ++i) {
        char c = text->bytes[i];
        if (c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) continue;
        if (i == 0 || c < '0' || c > '9') return false;
    }
    return text->length != 0;
}

static bool valid_operand(const ZyBytecode *module, size_t index, ZyInstruction ins)
{
    size_t locals = module->chunks[index].fn.local_count;
    size_t arg = ins.argument;
    switch (ins.op) {
    case ZY_BC_LOAD_CONST:
        return arg < module->constant_count;
    case ZY_BC_CHECK_TYPE:
        return arg <= ZY_TYPE_TASK;
    case ZY_BC_LOAD:
    case ZY_BC_STORE:
        return arg < locals;
    case ZY_BC_LOAD_GLOBAL:
        return arg < module->chunks[0].fn.local_count;
    case ZY_BC_LOAD_FUNC:
        return arg > 0 && arg < module->chunk_count;
    case ZY_BC_IMPORT:
        return arg < module->constant_count && module_name(module->constants[arg]);
    case ZY_BC_CALL:
        /* Caller frame, its locals, then the callee followed by arguments. */
        return arg < ZY_EXEC_MAX_SLOTS - 1 - locals;
    case ZY_BC_RETURN:
        return index != 0;
    case ZY_BC_HALT:
        return index == 0;
    default:
        return true;
    }
}

static bool invalid(const ZyChunk *chunk, size_t ip, ZyExecError *error, const char *why)
{
    return zy_exec_error(error, ip, "BytecodeError: %s at %.100s+%zu", why, chunk->fn.name, ip);
}

/* During the structural pass a zero marks an operand byte and UINT32_MAX
 * marks an instruction start. Check all code, even after an early RETURN. */
static bool layout(const ZyBytecode *module, size_t index, uint32_t *depths,
                   size_t *branches, ZyExecError *error)
{
    const ZyChunk *chunk = &module->chunks[index];
    ZyInstruction ins;
    for (size_t ip = 0; ip < chunk->size; ip = ins.next) {
        if (!zy_decode(chunk, ip, &ins)) {
            return invalid(chunk, ip, error, "unknown opcode or truncated operand");
        }
        if (!valid_operand(module, index, ins)) {
            return zy_exec_error(error, ip, "BytecodeError: invalid %s in %.100s+%zu",
                                 zy_opcodes[ins.op].name, chunk->fn.name, ip);
        }
        if (ins.next == chunk->size && ins.op != ZY_BC_RETURN &&
            ins.op != ZY_BC_HALT && ins.op != ZY_BC_JUMP) {
            return invalid(chunk, ip, error, "execution falls off end of code");
        }
        depths[ip] = UINT32_MAX;
        if (ins.op == ZY_BC_JUMP_IF_FALSE) (*branches)++;
    }
    /* All forward targets have boundaries now. */
    for (size_t ip = 0; ip < chunk->size; ip = ins.next) {
        zy_decode(chunk, ip, &ins);
        if ((ins.op == ZY_BC_JUMP || ins.op == ZY_BC_JUMP_IF_FALSE) &&
            (ins.argument >= chunk->size || !depths[ins.argument])) {
            return invalid(chunk, ip, error, "jump outside code or into an operand");
        }
    }
    return true;
}

typedef struct {
    uint32_t pc, depth;
} Path;

/* Visit each reachable instruction once. Follow one edge directly and save
 * only the alternative of each conditional branch, including loop backedges. */
static bool flow(ZyChunk *chunk, uint32_t *depths, Path *pending, ZyExecError *error)
{
    size_t limit = ZY_EXEC_MAX_SLOTS - 1 - chunk->fn.local_count;
    size_t count = 1;
    pending[0] = (Path){0, 0};
    chunk->max_stack = 0;
    while (count) {
        Path path = pending[--count];
        size_t ip = path.pc;
        size_t depth = path.depth;
        while (depths[ip] == UINT32_MAX) {
            depths[ip] = (uint32_t)depth;
            ZyInstruction ins;
            zy_decode(chunk, ip, &ins);
            const ZyOpcodeInfo *info = &zy_opcodes[ins.op];
            size_t pops = info->pops;
            if (ins.op == ZY_BC_CALL) pops += ins.argument;
            if (depth < pops) return invalid(chunk, ip, error, "stack underflow");
            if (ins.op == ZY_BC_RETURN || ins.op == ZY_BC_HALT) {
                if (depth != pops) return invalid(chunk, ip, error, "extra values at exit");
                break;
            }
            depth = depth - pops + info->pushes;
            if (depth > limit) return invalid(chunk, ip, error, "stack limit exceeded");
            if (depth > chunk->max_stack) chunk->max_stack = depth;
            if (ins.op == ZY_BC_JUMP_IF_FALSE) {
                pending[count++] = (Path){ins.argument, (uint32_t)depth};
            }
            ip = ins.op == ZY_BC_JUMP ? ins.argument : ins.next;
        }
        if (depths[ip] != depth) return invalid(chunk, ip, error, "inconsistent stack depth");
    }
    return true;
}

bool zy_validate(ZyBytecode *module, ZyExecError *error)
{
    if (!module || !module->heap || !module->chunks || !module->chunk_count ||
        module->chunk_count > ZY_EXEC_MAX_CHUNKS || module->chunks[0].fn.arity ||
        module->constant_count > ZY_EXEC_MAX_CONSTANTS ||
        module->constant_count > module->constant_capacity ||
        (module->constant_count && !module->constants)) {
        return zy_exec_error(error, 0, "BytecodeError: invalid module");
    }
    for (size_t i = 0; i < module->constant_count; i++) {
        if (!valid_constant(module->constants[i])) {
            return zy_exec_error(error, 0, "BytecodeError: invalid constant %zu", i);
        }
    }
    size_t remaining = ZY_EXEC_MAX_BYTES;
    for (size_t i = 0; i < module->chunk_count; i++) {
        ZyChunk *chunk = &module->chunks[i];
        const ZyFunction *fn = &chunk->fn;
        if (!fn->name || !*fn->name || fn->handler_count || fn->arity > fn->local_count ||
            fn->local_count >= ZY_EXEC_MAX_SLOTS || !chunk->code || !chunk->size ||
            chunk->size > chunk->capacity || chunk->size > remaining) {
            return zy_exec_error(error, 0, "BytecodeError: invalid chunk %zu", i);
        }
        remaining -= chunk->size;
        uint32_t *depths = calloc(chunk->size, sizeof *depths);
        if (!depths) return zy_exec_error(error, 0, "MemoryError: instruction map");
        size_t branches = 0;
        bool ok = layout(module, i, depths, &branches, error);
        if (ok) {
            Path *pending = malloc((branches + 1) * sizeof *pending);
            ok = pending ? flow(chunk, depths, pending, error)
                         : zy_exec_error(error, 0, "MemoryError: validation paths");
            free(pending);
        }
        free(depths);
        if (!ok) return false;
    }
    return true;
}
