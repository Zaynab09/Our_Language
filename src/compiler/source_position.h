#ifndef ZYRON_EXEC_SOURCE_POSITION_H
#define ZYRON_EXEC_SOURCE_POSITION_H

#include <stddef.h>
#include <string.h>

typedef struct {
    size_t offset, line, column;
} ZyExecPosition;

/* Convert a byte offset to one-based code-point coordinates for both the
 * CLI and saved locations. Nested functions may revisit an earlier offset. */
static inline void zy_exec_locate(ZyExecPosition *pos, const char *source, size_t end)
{
    if (!pos->line || pos->offset > end) {
        *pos = (ZyExecPosition){.line = 1, .column = 1};
    }
    if (!pos->offset && end >= 3 && !memcmp(source, "\xef\xbb\xbf", 3)) pos->offset = 3;
    while (pos->offset < end) {
        unsigned char ch = (unsigned char)source[pos->offset++];
        if (ch == '\r' || ch == '\n') {
            if (ch == '\r' || pos->offset < 2 || source[pos->offset - 2] != '\r') pos->line++;
            pos->column = 1;
        } else if ((ch & 0xc0) != 0x80) pos->column++;
    }
}

#endif
