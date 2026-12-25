#ifndef ZY_WIN_STREAM_H
#define ZY_WIN_STREAM_H

#include <windows.h>
#include <io.h>
#include <process.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>

/* Synchronous standard handles need not support OVERLAPPED. Only the
 * oldest request on each stream owns a worker. No worker touches the VM. */
typedef struct {
    HANDLE thread, stream;
    volatile LONG stop;
    bool writing, failed, eof;
    char *bytes;
    size_t length, capacity;
} WinStream;

static bool append_bytes(WinStream *s, const char *data, size_t n)
{
    if (n > SIZE_MAX - s->length) return false;
    if (s->length + n > s->capacity) {
        if (s->capacity > SIZE_MAX / 2) return false;
        size_t cap = s->capacity ? 2 * s->capacity : 256;
        char *p = realloc(s->bytes, cap);
        if (!p) return false;
        s->bytes = p;
        s->capacity = cap;
    }
    memcpy(s->bytes + s->length, data, n);
    s->length += n;
    return true;
}

static bool read_line(WinStream *s, bool console)
{
    WCHAR pair[2];
    int pending = 0;
    while (!InterlockedCompareExchange(&s->stop, 0, 0)) {
        DWORD n = 0;
        char data[4];
        if (console) {
            if (!ReadConsoleW(s->stream, pair + pending, 1, &n, NULL)) return false;
            if (n && !pending && IS_HIGH_SURROGATE(pair[0])) {
                pending = 1;
                continue;
            }
            if (n) {
                n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, pair, pending + 1,
                                        data, sizeof data, NULL, NULL);
                if (!n) return false;
                pending = 0;
            }
        } else if (!ReadFile(s->stream, data, 1, &n, NULL)) {
            DWORD error = GetLastError();
            if (error != ERROR_BROKEN_PIPE && error != ERROR_HANDLE_EOF) return false;
            n = 0;
        }
        if (!n) {
            s->eof = !s->length;
            return !pending;
        }
        if (data[0] == '\n') {
            if (s->length && s->bytes[s->length - 1] == '\r') s->length--;
            return true;
        }
        if (!append_bytes(s, data, n)) return false;
    }
    return false;
}

static bool write_all(WinStream *s, bool console)
{
    size_t pos = 0;
    while (pos < s->length && !InterlockedCompareExchange(&s->stop, 0, 0)) {
        DWORD n = 0, count = (DWORD)min(s->length - pos, 4096);
        if (console) {
            WCHAR wide[4096];
            while (count && pos + count < s->length &&
                   (s->bytes[pos + count] & 0xc0) == 0x80) count--;
            int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s->bytes + pos,
                                           count, wide, 4096);
            if (!size) return false;
            for (DWORD i = 0; i < (DWORD)size; i += n) {
                if (!WriteConsoleW(s->stream, wide + i, size - i, &n, NULL) || !n) return false;
            }
            pos += count;
        } else {
            if (!WriteFile(s->stream, s->bytes + pos, count, &n, NULL) || !n) return false;
            pos += n;
        }
    }
    return pos == s->length;
}

static unsigned __stdcall stream_worker(void *ptr)
{
    WinStream *s = ptr;
    DWORD mode;
    bool console = GetConsoleMode(s->stream, &mode) != 0;
    s->failed = !(s->writing ? write_all(s, console) : read_line(s, console));
    return 0;
}

static bool start_stream(WinStream *s, int fd, const char *data, size_t length)
{
    s->stream = (HANDLE)_get_osfhandle(fd);
    if (s->stream == INVALID_HANDLE_VALUE || !s->stream) return false;
    s->writing = data != NULL;
    if (length) {
        s->bytes = malloc(length);
        if (!s->bytes) return false;
        memcpy(s->bytes, data, length);
        s->length = length;
    }
    s->thread = (HANDLE)_beginthreadex(NULL, 0, stream_worker, s, 0, NULL);
    return s->thread != NULL;
}

static void close_stream(WinStream *s)
{
    if (s->thread) {
        InterlockedExchange(&s->stop, 1);
        /* Cancellation may race the interval before ReadFile/WriteFile. */
        while (WaitForSingleObject(s->thread, 0) == WAIT_TIMEOUT) {
            CancelSynchronousIo(s->thread);
            if (WaitForSingleObject(s->thread, 10) == WAIT_OBJECT_0) break;
        }
        CloseHandle(s->thread);
        s->thread = NULL;
    }
    free(s->bytes);
    s->bytes = NULL;
}
#endif
