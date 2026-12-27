#include "zyron/bytecode.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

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
    case ZY_VALUE_RUNE:
        return zy_exec_valid_rune(value.as.rune);
    case ZY_VALUE_OBJECT:
        return value.as.object && zy_is_text(value);
    default:
        return false;
    }
}

/* Module and attribute names must be identifiers, not paths or C string prefixes. */
static bool identifier_bytes(const char *bytes, size_t length)
{
    for (size_t i = 0; i < length; ++i) {
        char c = bytes[i];
        if (c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) continue;
        if (i == 0 || c < '0' || c > '9') return false;
    }
    return length != 0;
}

static bool identifier(ZyValue value)
{
    if (!zy_is_text(value)) return false;
    const ZyText *text = zy_text_view(value);
    return identifier_bytes(text->bytes, text->length);
}

static bool valid_operand(const ZyBytecode *module, size_t index, ZyInstruction ins)
{
    size_t locals = module->chunks[index].fn.local_count;
    size_t arg = ins.argument;
    switch (ins.op) {
    case ZY_BC_LOAD_CONST:
        return arg < module->constant_count;
    case ZY_BC_LOAD_BUILTIN:
        return arg < ZY_BUILTIN_COUNT;
    case ZY_BC_CHECK_TYPE:
        return arg <= ZY_TYPE_TASK;
    case ZY_BC_CHECK_VECTOR:
        return arg > ZY_TYPE_DYNAMIC && arg <= ZY_TYPE_TASK;
    case ZY_BC_BUILD_VECTOR:
        return zy_vector_element(ins.argument) > ZY_TYPE_DYNAMIC &&
               zy_vector_element(ins.argument) <= ZY_TYPE_TASK &&
               zy_vector_count(ins.argument) <= ZY_EXEC_MAX_SLOTS - 1 - locals;
    case ZY_BC_LOAD:
    case ZY_BC_STORE:
        return arg < locals;
    case ZY_BC_LOAD_GLOBAL:
        return arg < module->chunks[0].fn.local_count;
    case ZY_BC_LOAD_FUNC:
        if (arg == 0 || arg >= module->chunk_count) return false;
        return (index != 0 || !module->chunks[arg].capture_count) &&
               module->chunks[arg].parent_locals <= locals &&
               module->chunks[arg].parent_captures <= module->chunks[index].capture_count;
    case ZY_BC_LOAD_CAPTURE:
        return arg < module->chunks[index].capture_count;
    case ZY_BC_CAPTURE_LOCAL:
    case ZY_BC_CAPTURE_OUTER:
    case ZY_BC_ASYNC:
    case ZY_BC_STREAM:
        return false; /* descriptors cannot appear within executable code */
    case ZY_BC_EMIT:
        return module->chunks[index].is_stream;
    case ZY_BC_BUILD_LIST:
    case ZY_BC_BUILD_TUPLE:
    case ZY_BC_BUILD_SET:
        return arg <= ZY_EXEC_MAX_SLOTS - 1 - locals;
    case ZY_BC_BUILD_MAP:
        return arg <= (ZY_EXEC_MAX_SLOTS - 1 - locals) / 2;
    case ZY_BC_SPAN:
        return arg == 2 || arg == 3;
    case ZY_BC_AWAIT:
        return !index || module->chunks[index].is_async;
    case ZY_BC_SOURCE: {
        const ZyChunk *chunk = &module->chunks[index];
        return ins.next < chunk->size &&
               ((chunk->code[ins.next] == ZY_BC_AWAIT && arg == 5) ||
                (chunk->code[ins.next] == ZY_BC_TRIGGER && arg == 7));
    }
    case ZY_BC_IMPORT:
    case ZY_BC_GET_ATTR:
    case ZY_BC_SET_ATTR:
        return arg < module->constant_count && identifier(module->constants[arg]);
    case ZY_BC_BUILD_CLASS:
        return zy_class_operands(ins.argument) + zy_opcodes[ins.op].pops
               <= ZY_EXEC_MAX_SLOTS - 1 - locals;
    case ZY_BC_ATTEMPT:
        return arg > ins.next;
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

/* Decode all signatures first. Even a forward LOAD_FUNC can then validate
 * the child's capture sources in constant time, including in dead code. */
static bool signature(ZyChunk *chunk, size_t index, ZyExecError *error)
{
    chunk->capture_count = chunk->parent_locals = chunk->parent_captures = 0;
    chunk->entry = 0;
    ZyInstruction ins;
    while (zy_decode(chunk, chunk->entry, &ins) &&
           (ins.op == ZY_BC_CAPTURE_LOCAL || ins.op == ZY_BC_CAPTURE_OUTER)) {
        if (!index || ins.argument >= ZY_EXEC_MAX_SLOTS ||
            chunk->capture_count >= ZY_EXEC_MAX_SLOTS)
            return invalid(chunk, chunk->entry, error, "invalid capture descriptor");
        size_t *need = ins.op == ZY_BC_CAPTURE_LOCAL ? &chunk->parent_locals
                                                     : &chunk->parent_captures;
        if (*need <= ins.argument) *need = ins.argument + 1;
        chunk->capture_count++;
        chunk->entry = ins.next;
    }
    bool prefix = index && chunk->entry < chunk->size;
    chunk->is_async = prefix && chunk->code[chunk->entry] == ZY_BC_ASYNC;
    chunk->is_stream = prefix && chunk->code[chunk->entry] == ZY_BC_STREAM;
    if (chunk->is_async || chunk->is_stream) chunk->entry++;
    return chunk->entry < chunk->size || invalid(chunk, chunk->entry, error, "missing body");
}

static bool conditional_jump(ZyOpcode op)
{
    return op == ZY_BC_JUMP_IF_FALSE || op == ZY_BC_NEXT_OR_JUMP;
}

/* During the structural pass a zero marks an operand byte and UINT32_MAX
 * marks an instruction start. Check all code, even after an early RETURN. */
static bool layout(ZyBytecode *module, size_t index, uint32_t *depths,
                   size_t *branches, ZyExecError *error)
{
    ZyChunk *chunk = &module->chunks[index];
    chunk->rescue_count = 0;
    chunk->has_await = false;
    chunk->has_import = false;
    ZyInstruction ins;
    for (size_t ip = chunk->entry; ip < chunk->size; ip = ins.next) {
        if (!zy_decode(chunk, ip, &ins)) {
            return invalid(chunk, ip, error, "unknown opcode or truncated operand");
        }
        if (!valid_operand(module, index, ins)) {
            return zy_exec_error(error, ip, "BytecodeError: invalid %s in %.100s+%zu",
                                 zy_opcodes[ins.op].name, chunk->fn.name, ip);
        }
        if (ins.next == chunk->size && ins.op != ZY_BC_RETURN && ins.op != ZY_BC_TRIGGER &&
            ins.op != ZY_BC_HALT && ins.op != ZY_BC_JUMP) {
            return invalid(chunk, ip, error, "execution falls off end of code");
        }
        depths[ip] = UINT32_MAX;
        if (conditional_jump(ins.op)) (*branches)++;
        if (ins.op == ZY_BC_ATTEMPT) chunk->rescue_count++;
        if (ins.op == ZY_BC_AWAIT) chunk->has_await = true;
        if (ins.op == ZY_BC_IMPORT) chunk->has_import = true;
    }
    return true;
}

typedef struct {
    uint32_t pc, depth;
} Path;

/* Visit each reachable instruction once, including each rescue entry. */
static bool flow(ZyChunk *chunk, uint32_t *depths, Path *pending, ZyExecError *error)
{
    size_t limit = ZY_EXEC_MAX_SLOTS - 1 - chunk->fn.local_count;
    size_t count = 0;
    /* The VM builds handlers from the whole chunk. Even if an ATTEMPT is
     * skipped, its rescue target must be safe with one Fault on the stack. */
    for (size_t ip = chunk->entry; ip < chunk->size;) {
        ZyInstruction ins;
        zy_decode(chunk, ip, &ins);
        if ((ins.op == ZY_BC_JUMP || conditional_jump(ins.op) || ins.op == ZY_BC_ATTEMPT) &&
            (ins.argument >= chunk->size || !depths[ins.argument])) {
            return invalid(chunk, ip, error, "jump outside code or into an operand");
        }
        if (ins.op == ZY_BC_ATTEMPT) pending[count++] = (Path){ins.argument, 1};
        ip = ins.next;
    }
    pending[count++] = (Path){(uint32_t)chunk->entry, 0};
    chunk->max_stack = 0;
    while (count) {
        Path path = pending[--count];
        size_t ip = path.pc;
        size_t depth = path.depth;
        while (depths[ip] == UINT32_MAX) {
            if (depth > limit) return invalid(chunk, ip, error, "stack limit exceeded");
            if (depth > chunk->max_stack) chunk->max_stack = depth;
            depths[ip] = (uint32_t)depth;
            ZyInstruction ins;
            zy_decode(chunk, ip, &ins);
            const ZyOpcodeInfo *info = &zy_opcodes[ins.op];
            size_t pops = info->pops;
            if (ins.op == ZY_BC_CALL || ins.op == ZY_BC_BUILD_LIST || ins.op == ZY_BC_SPAN ||
                ins.op == ZY_BC_BUILD_TUPLE || ins.op == ZY_BC_BUILD_SET)
                pops += ins.argument;
            if (ins.op == ZY_BC_BUILD_MAP) pops += 2u * ins.argument;
            if (ins.op == ZY_BC_BUILD_VECTOR) pops += zy_vector_count(ins.argument);
            if (ins.op == ZY_BC_BUILD_CLASS) pops += zy_class_operands(ins.argument);
            if (depth < pops) return invalid(chunk, ip, error, "stack underflow");
            if (ins.op == ZY_BC_TRIGGER) break;
            if (ins.op == ZY_BC_EMIT && depth != 1)
                return invalid(chunk, ip, error, "emit requires exactly one item");
            if (ins.op == ZY_BC_ATTEMPT && depth != 0) {
                return invalid(chunk, ip, error, "attempt requires an empty stack");
            }
            if (ins.op == ZY_BC_RETURN || ins.op == ZY_BC_HALT) {
                if (depth != pops) return invalid(chunk, ip, error, "extra values at exit");
                break;
            }
            depth -= pops;
            if (conditional_jump(ins.op)) {
                pending[count++] = (Path){ins.argument, (uint32_t)depth};
            }
            depth += info->pushes;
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
        module->export_count >= ZY_EXEC_MAX_SLOTS ||
        module->export_count > module->chunks[0].fn.local_count ||
        (module->export_count && !module->exports) ||
        module->constant_count > ZY_EXEC_MAX_CONSTANTS ||
        module->constant_count > module->constant_capacity ||
        (module->constant_count && !module->constants)) {
        return zy_exec_error(error, 0, "BytecodeError: invalid module");
    }
    for (size_t i = 0; i < module->export_count; i++) {
        const ZyExport *entry = &module->exports[i];
        if (entry->slot >= module->chunks[0].fn.local_count || !entry->name ||
            !identifier_bytes(entry->name, strlen(entry->name)) ||
            (i && strcmp(module->exports[i - 1].name, entry->name) >= 0))
            return zy_exec_error(error, 0, "BytecodeError: invalid module export %zu", i);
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
        if (!signature(chunk, i, error)) return false;
    }
    for (size_t i = 0; i < module->chunk_count; i++) {
        ZyChunk *chunk = &module->chunks[i];
        uint32_t *depths = calloc(chunk->size, sizeof *depths);
        if (!depths) return zy_exec_error(error, 0, "MemoryError: instruction map");
        size_t branches = 0;
        bool ok = layout(module, i, depths, &branches, error);
        if (ok) {
            Path *pending = malloc((branches + chunk->rescue_count + 1) * sizeof *pending);
            ok = pending ? flow(chunk, depths, pending, error)
                         : zy_exec_error(error, 0, "MemoryError: validation paths");
            free(pending);
        }
        free(depths);
        if (!ok) return false;
    }
    return true;
}
