#ifndef ZYRON_DIAGNOSTIC_H
#define ZYRON_DIAGNOSTIC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ZY_ERROR_MESSAGE_CAPACITY 512

/* Source IDs are assigned by the shared source manager; 0 means unknown.
 * Byte ranges and their end coordinates are half-open; lines and Unicode
 * code-point columns are 1-based. */
typedef struct ZyDiagnosticSpan {
    uint32_t source_id;
    uint64_t start_byte;
    uint64_t end_byte;
    uint32_t line;
    uint32_t column;
    uint32_t end_line;
    uint32_t end_column;
} ZyDiagnosticSpan;

typedef enum ZyErrorPhase {
    ZY_PHASE_UNKNOWN = 0,
    ZY_PHASE_LEXER,
    ZY_PHASE_PARSER,
    ZY_PHASE_SEMANTIC,
    ZY_PHASE_COMPILER,
    ZY_PHASE_RUNTIME
} ZyErrorPhase;

/* Internal categories; stable fault names are returned by zy_error_fault_name. */
typedef enum ZyErrorCode {
    ZY_ERROR_NONE = 0,
    ZY_ERROR_LEXICAL,
    ZY_ERROR_SYNTAX,
    ZY_ERROR_NAME,
    ZY_ERROR_TYPE,
    ZY_ERROR_ATTRIBUTE,
    ZY_ERROR_CLASS,
    ZY_ERROR_METACLASS,
    ZY_ERROR_MODULE,
    ZY_ERROR_BYTECODE,
    ZY_ERROR_VALUE,
    ZY_ERROR_MEMORY,
    ZY_ERROR_RUNTIME,
    ZY_ERROR_INTERNAL,
    ZY_ERROR_SEMANTIC,
    ZY_ERROR_INDEX,
    ZY_ERROR_KEY,
    ZY_ERROR_ZERO_DIVISION,
    ZY_ERROR_STOP_ITERATION,
    ZY_ERROR_CANCELLED,
    ZY_ERROR_OVERFLOW,
    ZY_ERROR_RECURSION,
    ZY_ERROR_EOF,
    ZY_ERROR_IO
} ZyErrorCode;

typedef struct ZyError {
    ZyErrorCode code;
    ZyErrorPhase phase;
    ZyDiagnosticSpan span;
    bool message_truncated;
    char message[ZY_ERROR_MESSAGE_CAPACITY];
} ZyError;

bool zy_span_valid(ZyDiagnosticSpan span);
bool zy_error_present(const ZyError *error);
void zy_error_clear(ZyError *error);
void zy_error_set(ZyError *error, ZyErrorCode code, ZyErrorPhase phase,
                  ZyDiagnosticSpan span, const char *message);
const char *zy_error_code_name(ZyErrorCode code);
/* NULL for success and internal-only categories. */
const char *zy_error_fault_name(ZyErrorCode code);
const char *zy_error_phase_name(ZyErrorPhase phase);

/* snprintf-style: returns required bytes (excluding NUL), or -1 on failure.
 * Pass NULL, 0 to measure. A source name is borrowed for this call only. */
int zy_diagnostic_format(const ZyError *error, const char *source_name,
                         char *buffer, size_t capacity);
/* Extended format with the starting source line (UTF-8, without newline).
 * Caret is positioned in code points, not terminal display cells.
 * Falls back to the plain diagnostic if the line/column is unavailable. */
int zy_diagnostic_format_source(const ZyError *error, const char *source_name,
                                const char *source_line, char *buffer, size_t capacity);

#endif
