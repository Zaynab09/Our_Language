#include "zyron/bytecode.h"

#include <inttypes.h>
#include <string.h>

enum { PREVIEW_LIMIT = 80 };

/* Limit repeated previews and never let control characters break the listing. */
static void preview(FILE *out, const char *bytes, size_t length)
{
    size_t end = length;
    if (end > PREVIEW_LIMIT) {
        end = PREVIEW_LIMIT;
        while (end && ((unsigned char)bytes[end] & 0xc0) == 0x80) end--;
    }
    for (size_t i = 0; i < end; i++) {
        unsigned char c = (unsigned char)bytes[i];
        switch (c) {
        case '\0': fputs("\\0", out); break;
        case '\n': fputs("\\n", out); break;
        case '\r': fputs("\\r", out); break;
        case '\t': fputs("\\t", out); break;
        case '\\': fputs("\\\\", out); break;
        case '"':  fputs("\\\"", out); break;
        default:
            if (c < 32 || c == 127) fprintf(out, "\\x%02x", (unsigned)c);
            else fputc(c, out);
        }
    }
    if (end < length) fputs("...", out);
}

static void function_name(FILE *out, const ZyFunction *fn)
{
    size_t length = 0;
    while (length <= PREVIEW_LIMIT && fn->name[length]) length++;
    preview(out, fn->name, length);
}

static void constant(FILE *out, ZyValue value)
{
    switch (value.tag) {
    case ZY_VALUE_NIL: fputs("nil", out); break;
    case ZY_VALUE_LOGIC: fputs(value.as.logic ? "true" : "false", out); break;
    case ZY_VALUE_WHOLE: fprintf(out, "%" PRId64, value.as.whole); break;
    case ZY_VALUE_OCTET: fprintf(out, "octet(%u)", (unsigned)value.as.octet); break;
    case ZY_VALUE_RUNE: fprintf(out, "rune(U+%04" PRIX32 ")", value.as.rune); break;
    case ZY_VALUE_REAL: {
        char number[64];
        snprintf(number, sizeof number, "%.17g", value.as.real);
        fputs(number, out);
        if (!strpbrk(number, ".eE")) fputs(".0", out);
        break;
    }
    case ZY_VALUE_OBJECT: {
        const ZyText *text = zy_text_view(value);
        fputc('"', out);
        preview(out, text->bytes, text->length);
        fputc('"', out);
        break;
    }
    default: break; /* Other tags are rejected by zy_validate. */
    }
}

bool zy_disassemble(FILE *out, ZyBytecode *module, ZyExecError *error)
{
    if (!out) return zy_exec_error(error, 0, "BytecodeError: missing disassembly output");
    if (!zy_validate(module, error)) return false;
    for (size_t i = 0; i < module->chunk_count; i++) {
        const ZyChunk *chunk = &module->chunks[i];
        fprintf(out, "== [%zu] ", i);
        function_name(out, &chunk->fn);
        fprintf(out, " (args=%zu, locals=%zu, max_stack=%zu) ==\n",
                chunk->fn.arity, chunk->fn.local_count, chunk->max_stack);
        if (i == 0) {
            for (size_t j = 0; j < module->export_count; j++)
                fprintf(out, "      ; export %.80s = slot %" PRIu32 "\n",
                        module->exports[j].name, module->exports[j].slot);
        }
        ZyInstruction ins;
        for (size_t ip = 0; ip < chunk->size; ip = ins.next) {
            zy_decode(chunk, ip, &ins);
            const ZyOpcodeInfo *info = &zy_opcodes[ins.op];
            if (info->width) fprintf(out, "%04zu  %-14s %" PRIu32, ip, info->name, ins.argument);
            else fprintf(out, "%04zu  %s", ip, info->name);
            if (ins.op == ZY_BC_LOAD_CONST || ins.op == ZY_BC_IMPORT ||
                ins.op == ZY_BC_GET_ATTR || ins.op == ZY_BC_SET_ATTR) {
                fputs("  ; ", out);
                constant(out, module->constants[ins.argument]);
            } else if (ins.op == ZY_BC_LOAD_BUILTIN) {
                fprintf(out, "  ; %s", zy_builtins[ins.argument].fn.name);
            } else if (ins.op == ZY_BC_BUILD_CLASS) {
                fprintf(out, "  ; members=%" PRIu32 "%s%s", ins.argument >> ZY_CLASS_SHIFT,
                        (ins.argument & ZY_CLASS_BASE) ? ", base" : "",
                        (ins.argument & ZY_CLASS_META) ? ", meta" : "");
            } else if (ins.op == ZY_BC_LOAD_FUNC) {
                fputs("  ; ", out);
                function_name(out, &module->chunks[ins.argument].fn);
            } else if (ins.op == ZY_BC_CHECK_TYPE) {
                fprintf(out, "  ; %s", zy_type_name((ZyType)ins.argument));
            } else if (ins.op == ZY_BC_BUILD_VECTOR || ins.op == ZY_BC_CHECK_VECTOR) {
                fprintf(out, "  ; vector[%s]", zy_type_name(zy_vector_element(ins.argument)));
                if (ins.op == ZY_BC_BUILD_VECTOR)
                    fprintf(out, ", count=%" PRIu32, zy_vector_count(ins.argument));
            }
            if (fputc('\n', out) == EOF || ferror(out))
                return zy_exec_error(error, ip, "IOError: cannot write disassembly");
        }
    }
    return true;
}
