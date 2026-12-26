#include "zyron/diagnostic.h"

#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

bool zy_span_valid(ZyDiagnosticSpan span)
{
    return span.source_id != 0 && span.line != 0 && span.column != 0 &&
           span.end_line != 0 && span.end_column != 0 &&
           span.start_byte <= span.end_byte &&
           (span.line < span.end_line ||
            (span.line == span.end_line && span.column <= span.end_column));
}

bool zy_error_present(const ZyError *error)
{
    return error != NULL && error->code != ZY_ERROR_NONE;
}

void zy_error_clear(ZyError *error)
{
    if (error != NULL) {
        *error = (ZyError){0};
    }
}

void zy_error_set(ZyError *error, ZyErrorCode code, ZyErrorPhase phase,
                  ZyDiagnosticSpan span, const char *message)
{
    if (error == NULL) {
        return;
    }
    if (code == ZY_ERROR_NONE) {
        zy_error_clear(error);
        return;
    }
    ZyError next = {0};
    next.code = code;
    next.phase = phase;
    next.span = span;
    const char *text = message != NULL ? message : "";
    size_t length = strlen(text);
    size_t count = length < sizeof(next.message) ? length : sizeof(next.message) - 1;
    /* Do not split a UTF-8 sequence when shortening valid UTF-8 input. */
    if (count < length) {
        while (count > 0 && ((unsigned char)text[count] & 0xc0u) == 0x80u) {
            --count;
        }
    }
    memcpy(next.message, text, count);
    next.message[count] = '\0';
    next.message_truncated = count < length;
    *error = next;
}

const char *zy_error_code_name(ZyErrorCode code)
{
    switch (code) {
        case ZY_ERROR_NONE: return "none";
        case ZY_ERROR_LEXICAL: return "lexical";
        case ZY_ERROR_SYNTAX: return "syntax";
        case ZY_ERROR_NAME: return "name";
        case ZY_ERROR_TYPE: return "type";
        case ZY_ERROR_ATTRIBUTE: return "attribute";
        case ZY_ERROR_CLASS: return "class";
        case ZY_ERROR_METACLASS: return "metaclass";
        case ZY_ERROR_MODULE: return "module";
        case ZY_ERROR_BYTECODE: return "bytecode";
        case ZY_ERROR_VALUE: return "value";
        case ZY_ERROR_MEMORY: return "memory";
        case ZY_ERROR_RUNTIME: return "runtime";
        case ZY_ERROR_INTERNAL: return "internal";
        case ZY_ERROR_SEMANTIC: return "semantic";
        case ZY_ERROR_INDEX: return "index";
        case ZY_ERROR_KEY: return "key";
        case ZY_ERROR_ZERO_DIVISION: return "zero_division";
        case ZY_ERROR_STOP_ITERATION: return "stop_iteration";
        case ZY_ERROR_CANCELLED: return "cancelled";
        case ZY_ERROR_OVERFLOW: return "overflow";
        case ZY_ERROR_RECURSION: return "recursion";
        case ZY_ERROR_EOF: return "eof";
        case ZY_ERROR_IO: return "io";
        default: return "unknown";
    }
}

const char *zy_error_fault_name(ZyErrorCode code)
{
    switch (code) {
        case ZY_ERROR_LEXICAL: return "LexicalError";
        case ZY_ERROR_SYNTAX: return "SyntaxError";
        case ZY_ERROR_SEMANTIC: return "SemanticError";
        case ZY_ERROR_TYPE: return "TypeError";
        case ZY_ERROR_NAME: return "NameError";
        case ZY_ERROR_ATTRIBUTE: return "AttributeError";
        case ZY_ERROR_INDEX: return "IndexError";
        case ZY_ERROR_KEY: return "KeyError";
        case ZY_ERROR_VALUE: return "ValueError";
        case ZY_ERROR_ZERO_DIVISION: return "ZeroDivisionError";
        case ZY_ERROR_MEMORY: return "MemoryError";
        case ZY_ERROR_MODULE: return "ImportError";
        case ZY_ERROR_RUNTIME: return "RuntimeError";
        case ZY_ERROR_STOP_ITERATION: return "StopIteration";
        case ZY_ERROR_METACLASS: return "MetaclassError";
        case ZY_ERROR_CANCELLED: return "CancelledError";
        case ZY_ERROR_OVERFLOW: return "OverflowError";
        case ZY_ERROR_RECURSION: return "RecursionError";
        case ZY_ERROR_EOF: return "EOFError";
        case ZY_ERROR_IO: return "IOError";
        default: return NULL;
    }
}

const char *zy_error_phase_name(ZyErrorPhase phase)
{
    switch (phase) {
        case ZY_PHASE_LEXER: return "lexer";
        case ZY_PHASE_PARSER: return "parser";
        case ZY_PHASE_SEMANTIC: return "semantic";
        case ZY_PHASE_COMPILER: return "compiler";
        case ZY_PHASE_RUNTIME: return "runtime";
        default: return "unknown";
    }
}

int zy_diagnostic_format(const ZyError *error, const char *source_name,
                         char *buffer, size_t capacity)
{
    if ((buffer == NULL && capacity != 0) || !zy_error_present(error)) {
        if (buffer != NULL && capacity != 0) {
            buffer[0] = '\0';
        }
        return -1;
    }
    const char *source = source_name != NULL ? source_name : "<source>";
    const char *suffix = error->message_truncated ? " [truncated]" : "";
    if (zy_span_valid(error->span)) {
        return snprintf(buffer, capacity, "%s:%" PRIu32 ":%" PRIu32
                        ": %s error [%s]: %s%s", source, error->span.line,
                        error->span.column, zy_error_phase_name(error->phase),
                        zy_error_code_name(error->code), error->message, suffix);
    }
    return snprintf(buffer, capacity, "%s error [%s]: %s%s",
                    zy_error_phase_name(error->phase), zy_error_code_name(error->code),
                    error->message, suffix);
}

int zy_diagnostic_format_source(const ZyError *error, const char *source_name,
                                const char *source_line, char *buffer, size_t capacity)
{
    int base = zy_diagnostic_format(error, source_name, buffer, capacity);
    if (base < 0 || source_line == NULL || !zy_span_valid(error->span) ||
        strpbrk(source_line, "\r\n\t") != NULL) {
        return base;
    }
    size_t columns = 0;
    for (const unsigned char *p = (const unsigned char *)source_line; *p; ++p) {
        if ((*p & 0xc0u) != 0x80u) {
            ++columns;
        }
    }
    size_t offset = (size_t)error->span.column - 1;
    if (offset > columns || offset > INT_MAX) {
        return base;
    }
    int extra = snprintf(NULL, 0, "\n%s\n%*s^", source_line, (int)offset, "");
    if (extra < 0 || base > INT_MAX - extra) {
        return -1;
    }
    if (buffer != NULL && capacity > (size_t)base) {
        snprintf(buffer + base, capacity - (size_t)base, "\n%s\n%*s^",
                 source_line, (int)offset, "");
    }
    return base + extra;
}
