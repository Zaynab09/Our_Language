#define _XOPEN_SOURCE 700

#include "loader.h"
#include "../compiler/source_position.h"

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static ZyBytecode *compile_file(FILE *file, const char *path, ZyExecError *error)
{
    struct stat info;
    if (fstat(fileno(file), &info) != 0 || !S_ISREG(info.st_mode) ||
        info.st_size < 0 || info.st_size > ZY_EXEC_MAX_BYTES) {
        zy_exec_error(error, 0, "%s: expected a regular source file of at most %u bytes",
                      path, ZY_EXEC_MAX_BYTES);
        return NULL;
    }
    size_t length = (size_t)info.st_size;
    char *source = malloc(length + 1);
    if (!source) {
        zy_exec_error(error, 0, "MemoryError: cannot read %s", path);
        return NULL;
    }
    if (fread(source, 1, length, file) != length || fgetc(file) != EOF || ferror(file)) {
        zy_exec_error(error, 0, "%s: cannot read source or file changed while reading", path);
        free(source);
        return NULL;
    }
    source[length] = '\0';
    ZyExecError diagnostic = {0};
    ZyBytecode *module = zy_compile_source(source, length, &diagnostic);
    if (!module) {
        ZyExecPosition pos = {0};
        zy_exec_locate(&pos, source, diagnostic.offset < length ? diagnostic.offset : length);
        zy_exec_error(error, diagnostic.offset, "%s:%zu:%zu: %s",
                      path, pos.line, pos.column, diagnostic.message);
    }
    free(source);
    return module;
}

ZyBytecode *zy_load_program(const char *path, bool binary, ZyExecError *error)
{
    FILE *file = fopen(path, "rb");
    if (!file) {
        zy_exec_error(error, 0, "%s: %s", path, strerror(errno));
        return NULL;
    }
    ZyBytecode *module = binary ? zy_bytecode_read(file, error)
                                : compile_file(file, path, error);
    fclose(file);
    return module;
}

/* Block zero's name can identify the source even when -o renames the binary.
 * Both inputs are canonical paths. Only a shared directory prefix is removed. */
static const char module_prefix[] = "<module> ";

typedef struct {
    size_t parents;
    const char *tail;
} RelativePath;

static RelativePath relative_to_output(const char *output, const char *source)
{
    size_t common = 0;
    for (size_t i = 0; output[i] && output[i] == source[i]; i++)
        if (output[i] == '/') common = i + 1;
    size_t parents = 0;
    for (const char *p = output + common; *p; p++)
        if (*p == '/') parents++;
    return (RelativePath){parents, source + common};
}

bool zy_set_module_origin(ZyBytecode *module, const char *source, const char *output,
                          ZyExecError *error)
{
    char src[PATH_MAX], dest[PATH_MAX];
    if (!realpath(source, src) || !realpath(output, dest))
        return zy_exec_error(error, 0, "Cannot determine module origin: %s", strerror(errno));

    RelativePath path = relative_to_output(dest, src);
    size_t tail_size = strlen(path.tail) + 1;
    char *name = malloc(sizeof module_prefix - 1 + 3 * path.parents + tail_size);
    if (!name) return zy_exec_error(error, 0, "MemoryError: module origin");
    memcpy(name, module_prefix, sizeof module_prefix - 1);
    char *p = name + sizeof module_prefix - 1;
    for (size_t i = 0; i < path.parents; i++, p += 3) memcpy(p, "../", 3);
    memcpy(p, path.tail, tail_size);
    free((void *)module->chunks[0].fn.name);
    module->chunks[0].fn.name = name;
    return true;
}

/* Code and canonical paths live until the entire run ends. The VM owns
 * initialization and bindings, including retries after a failed use. */
typedef struct {
    const char *const *dirs;
    size_t dir_count;
    ZyModuleSource files[ZY_EXEC_MAX_MODULES + 1];
    size_t count;
    const char *origin;
} Loader;

/* Compare only paths found by resolve(). Never open a path from bytecode. */
static bool is_root_source(const Loader *loader, const char *path)
{
    const char *origin = loader->origin;
    if (!origin) return false;
    RelativePath candidate = relative_to_output(loader->files[0].path, path);
    for (size_t i = 0; i < candidate.parents; i++) {
        if (strncmp(origin, "../", 3) != 0) return false;
        origin += 3;
    }
    return strcmp(origin, candidate.tail) == 0;
}

static char *resolve(const Loader *loader, const char *parent, const char *name,
                     bool *binary, ZyExecError *error)
{
    /* Search beside the defining file, even for a use inside an exported
     * function called long after that file has finished initializing. */
    for (size_t i = 0; i <= loader->dir_count; i++) {
        const char *dir = i ? loader->dirs[i - 1] : parent;
        size_t n = i ? strlen(dir) : (size_t)(strrchr(parent, '/') - parent);
        for (unsigned format = 0; format < 2; format++) {
            char candidate[PATH_MAX];
            const char *suffix = format ? ".zybc" : ".zy";
            if (n >= sizeof candidate ||
                snprintf(candidate, sizeof candidate, "%.*s/%s%s", (int)n, dir, name, suffix)
                    >= (int)sizeof candidate) {
                zy_exec_error(error, 0, "ImportError: module path too long for %s", name);
                return NULL;
            }
            char *path = realpath(candidate, NULL);
            if (path) {
                *binary = format != 0;
                return path;
            }
            if (errno != ENOENT && errno != ENOTDIR) {
                zy_exec_error(error, 0, "ImportError: %s: %s", candidate, strerror(errno));
                return NULL;
            }
        }
    }
    zy_exec_error(error, 0, "ImportError: module '%s' not found (from %s)", name, parent);
    return NULL;
}

static bool load_module(void *context, const ZyBytecode *from, const char *name,
                        ZyModuleSource *result, ZyExecError *error)
{
    Loader *loader = context;
    size_t parent = 0;
    while (parent < loader->count && loader->files[parent].code != from) parent++;
    if (parent == loader->count) return zy_exec_error(error, 0, "ImportError: unknown importer");
    bool binary;
    char *path = resolve(loader, loader->files[parent].path, name, &binary, error);
    if (!path) return false;
    if (is_root_source(loader, path)) {
        *result = (ZyModuleSource){loader->files[0].code, loader->origin};
        free(path);
        return true;
    }
    for (size_t i = 0; i < loader->count; i++) {
        if (strcmp(loader->files[i].path, path) == 0) {
            *result = loader->files[i];
            free(path);
            return true;
        }
    }
    if (loader->count > ZY_EXEC_MAX_MODULES) {
        free(path);
        return zy_exec_error(error, 0, "ImportError: module limit reached at '%s'", name);
    }
    ZyBytecode *code = zy_load_program(path, binary, error);
    if (!code) {
        free(path);
        return false;
    }
    *result = (ZyModuleSource){code, path};
    loader->files[loader->count++] = *result;
    return true;
}

bool zy_run_program(ZyBytecode *module, const char *path, const char *const *dirs,
                    size_t count, ZyExecError *error)
{
    char *root = realpath(path, NULL);
    if (!root) return zy_exec_error(error, 0, "%s: %s", path, strerror(errno));
    Loader loader = {.dirs = dirs, .dir_count = count, .files = {{module, root}}, .count = 1};
    const char *name = module->chunks[0].fn.name;
    if (strncmp(name, module_prefix, sizeof module_prefix - 1) == 0)
        loader.origin = name + sizeof module_prefix - 1;
    bool ok = zy_vm_execute(module, stdin, stdout, load_module, &loader, error);
    for (size_t i = 1; i < loader.count; i++) {
        zy_bytecode_free(loader.files[i].code);
        free((void *)loader.files[i].path);
    }
    free(root);
    return ok;
}
