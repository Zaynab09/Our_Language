#include "vm_internal.h"
#include "zyron/conversion.h"

#include <stdlib.h>
#include <string.h>

/* One identity per builtin per run. User code can pass it to another
 * function or shadow its name without changing any existing references. */
bool zy_vm_load_builtin(VM *vm, ZyBuiltin id)
{
    if (!vm->builtins[id])
        vm->builtins[id] = zy_closure_new(vm->state.heap, &zy_builtins[id].fn, NULL, 0, NULL, NULL);
    if (!vm->builtins[id]) return zy_vm_value_error(vm, ZY_VAL_OOM);
    vm->state.stack[vm->state.top++] = zy_from_object(vm->builtins[id]);
    return true;
}

ZyBuiltin zy_vm_builtin(const VM *vm, ZyValue value)
{
    if (value.tag == ZY_VALUE_OBJECT) {
        for (size_t i = 0; i < ZY_BUILTIN_COUNT; i++)
            if (value.as.object == vm->builtins[i]) return (ZyBuiltin)i;
    }
    return ZY_BUILTIN_COUNT;
}

static bool write_value(VM *vm, ZyValue value)
{
    ZyValue text;
    ZyValueStatus status = zy_value_to_text(vm->state.heap, value, &text);
    if (status != ZY_VAL_OK) return zy_vm_value_error(vm, status);
    const ZyText *view = zy_text_view(text);
    return fwrite(view->bytes, 1, view->length, vm->out) == view->length ||
           zy_vm_error(vm, ZY_ERROR_IO, "cannot write output");
}

static bool read_line(VM *vm, ZyValue *result)
{
    /* Flush even for input() without a prompt, after an earlier show(). */
    if (fflush(vm->out) == EOF) return zy_vm_error(vm, ZY_ERROR_IO, "cannot flush output");
    char *bytes = NULL;
    size_t length = 0, capacity = 0;
    int ch;
    while ((ch = fgetc(vm->in)) != EOF && ch != '\n') {
        if (length == capacity) {
            if (capacity == ZY_EXEC_MAX_BYTES) {
                /* A CRLF terminator does not count against the byte limit. */
                if (ch == '\r' && fgetc(vm->in) == '\n') break;
                free(bytes);
                while ((ch = fgetc(vm->in)) != EOF && ch != '\n') {}
                if (ferror(vm->in)) return zy_vm_error(vm, ZY_ERROR_IO, "cannot read input");
                return zy_vm_error(vm, ZY_ERROR_VALUE, "input line too long");
            }
            capacity = capacity ? capacity * 2 : 128;
            char *grown = realloc(bytes, capacity);
            if (!grown) {
                free(bytes);
                return zy_vm_value_error(vm, ZY_VAL_OOM);
            }
            bytes = grown;
        }
        bytes[length++] = (char)ch;
    }
    if (ch == EOF && (ferror(vm->in) || length == 0)) {
        free(bytes);
        return ferror(vm->in) ? zy_vm_error(vm, ZY_ERROR_IO, "cannot read input")
                              : zy_vm_error(vm, ZY_ERROR_EOF, "input reached end of file");
    }
    if (ch == '\n' && length && bytes[length - 1] == '\r') length--;
    ZyValueStatus status = zy_text_new(vm->state.heap, bytes, length, result);
    free(bytes);
    return status == ZY_VAL_OK || zy_vm_value_error(vm, status);
}

bool zy_vm_call_builtin(VM *vm, ZyBuiltin id, size_t argc)
{
    size_t slot = vm->state.top - argc - 1;
    const ZyBuiltinInfo *info = &zy_builtins[id];
    if (argc < info->minimum || argc > info->maximum)
        return zy_vm_error(vm, ZY_ERROR_TYPE, "wrong number of arguments to %s: got %zu",
                           info->fn.name, argc);

    ZyValue *args = &vm->state.stack[slot + 1];
    ZyValue result = zy_nil();
    ZyValueStatus status = ZY_VAL_OK;
    switch (id) {
    case ZY_BUILTIN_SHOW:
        for (size_t i = 0; i < argc; i++) {
            if (i && fputc(' ', vm->out) == EOF) return zy_vm_error(vm, ZY_ERROR_IO, "show failed");
            if (!write_value(vm, args[i])) return false;
        }
        if (fputc('\n', vm->out) == EOF) return zy_vm_error(vm, ZY_ERROR_IO, "show failed");
        break;
    case ZY_BUILTIN_INPUT:
        if (argc && !write_value(vm, args[0])) return false;
        if (!read_line(vm, &result)) return false;
        break;
    case ZY_BUILTIN_SET: return zy_vm_set(vm, argc);
    case ZY_BUILTIN_LEN: {
        uint64_t length;
        if (!zy_vm_length(vm, args[0], &length)) return false;
        if (length > INT64_MAX) return zy_vm_error(vm, ZY_ERROR_OVERFLOW, "length exceeds whole");
        result = zy_whole((int64_t)length);
        break;
    }
    case ZY_BUILTIN_TYPE: {
        const char *name = zy_type_name(zy_value_type(args[0]));
        status = zy_text_new(vm->state.heap, name, strlen(name), &result);
        break;
    }
    case ZY_BUILTIN_WHOLE:
    case ZY_BUILTIN_REAL:
        status = id == ZY_BUILTIN_WHOLE ? zy_to_whole(args[0], &result)
                                        : zy_to_real(args[0], &result);
        if (status == ZY_VAL_BAD_TYPE)
            return zy_vm_error(vm, ZY_ERROR_TYPE, "cannot convert %s to %s",
                               zy_type_name(zy_value_type(args[0])), info->fn.name);
        if (status == ZY_VAL_BAD_VALUE)
            return zy_vm_error(vm, ZY_ERROR_VALUE, "invalid value for %s", info->fn.name);
        if (status == ZY_VAL_OVERFLOW)
            return zy_vm_error(vm, ZY_ERROR_OVERFLOW, "value out of range for %s", info->fn.name);
        break;
    case ZY_BUILTIN_TEXT: status = zy_value_to_text(vm->state.heap, args[0], &result); break;
    case ZY_BUILTIN_CANCEL:
        if (!zy_vm_cancel(vm)) return false;
        result = vm->state.stack[slot + 1];
        break;
    case ZY_BUILTIN_SPAN:
    case ZY_BUILTIN_ITER:
    case ZY_BUILTIN_NEXT: {
        ZyOpcode op = id == ZY_BUILTIN_SPAN ? ZY_BC_SPAN :
                      id == ZY_BUILTIN_ITER ? ZY_BC_ITER : ZY_BC_NEXT;
        if (!zy_vm_iteration(vm, op, argc)) return false;
        /* next(stream) may have reallocated the stack. */
        result = vm->state.stack[slot + 1];
        break;
    }
    default: return zy_exec_error(vm->error, vm->ip, "InternalError: unknown builtin");
    }
    if (status != ZY_VAL_OK) return zy_vm_value_error(vm, status);
    vm->state.stack[slot] = result;
    vm->state.top = slot + 1;
    return true;
}
