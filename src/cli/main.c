#define _XOPEN_SOURCE 700

#include "loader.h"

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int usage(FILE *stream)
{
    fputs("Usage: zyron run FILE.zy [-I DIR]...\n"
          "       zyron compile FILE.zy [-o FILE.zybc]\n"
          "       zyron exec FILE.zybc [-I DIR]...\n"
          "       zyron disasm FILE.zybc\n", stream);
    return stream == stdout ? 0 : 2;
}

/* A failed build must leave both the source and any previous output intact. */
static bool save(const char *source, const char *dest, ZyBytecode *module, ZyExecError *error)
{
    char path[PATH_MAX], temp[PATH_MAX];
    if (!dest) {
        size_t n = strlen(source);
        const char *suffix = n >= 3 && strcmp(source + n - 3, ".zy") == 0 ? "bc" : ".zybc";
        if (snprintf(path, sizeof path, "%s%s", source, suffix) >= (int)sizeof path)
            return zy_exec_error(error, 0, "Output path too long");
        dest = path;
    }

    struct stat in, out;
    if (stat(source, &in) != 0) return zy_exec_error(error, 0, "%s: %s", source, strerror(errno));
    if (lstat(dest, &out) == 0) {
        if (!S_ISREG(out.st_mode) || (in.st_dev == out.st_dev && in.st_ino == out.st_ino))
            return zy_exec_error(error, 0, "Refusing to overwrite %s", dest);
    } else if (errno != ENOENT) {
        return zy_exec_error(error, 0, "%s: %s", dest, strerror(errno));
    }
    if (snprintf(temp, sizeof temp, "%s.tmp.XXXXXX", dest) >= (int)sizeof temp)
        return zy_exec_error(error, 0, "Output path too long");
    int fd = mkstemp(temp);
    if (fd < 0) return zy_exec_error(error, 0, "%s: %s", dest, strerror(errno));
    FILE *file = fdopen(fd, "wb");
    if (!file) {
        zy_exec_error(error, 0, "%s: %s", dest, strerror(errno));
        close(fd);
        unlink(temp);
        return false;
    }
    /* The temporary file is already in the final output directory. */
    bool ok = zy_set_module_origin(module, source, temp, error) &&
              zy_bytecode_write(file, module, error);
    if (fclose(file) != 0 && ok) ok = zy_exec_error(error, 0, "%s: %s", dest, strerror(errno));
    if (ok && rename(temp, dest) != 0) ok = zy_exec_error(error, 0, "%s: %s", dest, strerror(errno));
    if (!ok) unlink(temp);
    return ok;
}

int main(int argc, char **argv)
{
    if (argc == 2 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h")))
        return usage(stdout);
    if (argc < 3) return usage(stderr);

    bool run = !strcmp(argv[1], "run"), exec = !strcmp(argv[1], "exec");
    bool compile = !strcmp(argv[1], "compile"), disasm = !strcmp(argv[1], "disasm");
    if (!run && !exec && !compile && !disasm) return usage(stderr);
    const char *source = NULL, *dest = NULL;
    const char *dirs[64];
    size_t count = 0;
    for (int i = 2; i < argc; i++) {
        if ((run || exec) && !strncmp(argv[i], "-I", 2)) {
            if (count == sizeof dirs / sizeof dirs[0]) return usage(stderr);
            const char *dir = argv[i] + 2;
            if (!*dir && i + 1 < argc) dir = argv[++i];
            if (!*dir) return usage(stderr);
            dirs[count++] = dir;
        } else if (compile && !dest && !strcmp(argv[i], "-o") && i + 1 < argc) {
            dest = argv[++i];
            if (!*dest) return usage(stderr);
        } else if (!source && argv[i][0] && argv[i][0] != '-') {
            source = argv[i];
        } else {
            return usage(stderr);
        }
    }
    if (!source) return usage(stderr);

    ZyExecError error = {0};
    ZyBytecode *module = zy_load_program(source, exec || disasm, &error);
    bool ok = false;
    if (module) {
        if (compile) ok = save(source, dest, module, &error);
        else if (disasm) ok = zy_disassemble(stdout, module, &error);
        else ok = zy_run_program(module, source, dirs, count, &error);
        zy_bytecode_free(module);
        if (ok && fflush(stdout) == EOF) ok = zy_exec_error(&error, 0, "Output failed");
    }
    if (!ok) fprintf(stderr, "%s\n", error.message);
    return ok ? 0 : 1;
}
