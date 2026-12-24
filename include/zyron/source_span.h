#ifndef ZYRON_SOURCE_SPAN_H
#define ZYRON_SOURCE_SPAN_H

#include <stddef.h>
#include <stdint.h>

/* Shared by Lexer, AST and Diagnostics. Half-open byte range [begin, end) in
 * the source file_id. Not the ZYRON `span` type, see collections/span.h. */
typedef struct {
    uint32_t file_id;
    size_t begin, end;
} ZySourceSpan;

#endif
