#define _XOPEN_SOURCE 700

#include "loader.h"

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
        size_t line = 1, column = 1;
        for (size_t i = 0; i < diagnostic.offset && i < length; i++) {
            if (source[i] == '\n') {
                line++;
                column = 1;
            } else {
                column++;
            }
        }
        zy_exec_error(error, diagnostic.offset, "%s:%zu:%zu: %s",
                      path, line, column, diagnostic.message);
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

/* Cache only successful imports. A rescued failure may be retried. */
enum { MAX_DEPTH = 32 };
typedef struct {
    const char *const *dirs;
    size_t dir_count;
    char *loaded[ZY_EXEC_MAX_MODULES];
    size_t count;
    const char *active[MAX_DEPTH];
    size_t depth;
    const char *origin;
} Loader;

/* Compare only paths found by resolve(). Never open a path from bytecode. */
static bool is_root_source(const Loader *loader, const char *path)
{
    const char *origin = loader->origin;
    if (!origin) return false;
    RelativePath candidate = relative_to_output(loader->active[0], path);
    for (size_t i = 0; i < candidate.parents; i++) {
        if (strncmp(origin, "../", 3) != 0) return false;
        origin += 3;
    }
    return strcmp(origin, candidate.tail) == 0;
}

static char *resolve(const Loader *loader, const char *name, ZyExecError *error)
{
    const char *parent = loader->active[loader->depth - 1];
    /* All active paths are absolute. Search beside the importer first. */
    for (size_t i = 0; i <= loader->dir_count; i++) {
        const char *dir = i ? loader->dirs[i - 1] : parent;
        size_t n = i ? strlen(dir) : (size_t)(strrchr(parent, '/') - parent);
        char candidate[PATH_MAX];
        if (n >= sizeof candidate ||
            snprintf(candidate, sizeof candidate, "%.*s/%s.zy", (int)n, dir, name)
                >= (int)sizeof candidate) {
            zy_exec_error(error, 0, "ImportError: module path too long for %s", name);
            return NULL;
        }
        char *path = realpath(candidate, NULL);
        if (path) return path;
        if (errno != ENOENT && errno != ENOTDIR) {
            zy_exec_error(error, 0, "ImportError: %s: %s", candidate, strerror(errno));
            return NULL;
        }
    }
    zy_exec_error(error, 0, "ImportError: module '%s' not found (from %s)", name, parent);
    return NULL;
}

static void report_cycle(const Loader *loader, size_t start, const char *source,
                         ZyExecError *error)
{
    char chain[sizeof error->message];
    size_t used = 0;
    for (size_t i = start; i <= loader->depth; i++) {
        const char *path = i == start || i == loader->depth ? source : loader->active[i];
        const char *name = strrchr(path, '/') + 1;
        size_t n = strcspn(name, ".");
        int written = snprintf(chain + used, sizeof chain - used, "%s%.*s",
                               i == start ? "" : " -> ", (int)n, name);
        if (written < 0 || (size_t)written >= sizeof chain - used) break;
        used += (size_t)written;
    }
    zy_exec_error(error, 0, "ImportError: cyclic import: %s", chain);
}

static bool import_module(void *context, const char *name, size_t *id, ZyExecError *error)
{
    Loader *loader = context;
    char *path = resolve(loader, name, error);
    if (!path) return false;
    for (size_t i = 0; i < loader->depth; i++) {
        if (strcmp(loader->active[i], path) == 0 || (i == 0 && is_root_source(loader, path))) {
            report_cycle(loader, i, path, error);
            free(path);
            return false;
        }
    }
    for (size_t i = 0; i < loader->count; i++) {
        if (strcmp(loader->loaded[i], path) == 0) {
            free(path);
            *id = i;
            return true;
        }
    }
    /* Reserve space for each in-flight import, excluding the entry file. */
    if (loader->depth == MAX_DEPTH || loader->count + loader->depth - 1 >= ZY_EXEC_MAX_MODULES) {
        free(path);
        return zy_exec_error(error, 0, "ImportError: module limit reached at '%s'", name);
    }

    loader->active[loader->depth++] = path;
    ZyBytecode *module = zy_load_program(path, false, error);
    bool ok = module && zy_vm_run(module, stdout, import_module, loader, error);
    zy_bytecode_free(module);
    loader->depth--;
    if (!ok) {
        free(path);
        return false;
    }
    *id = loader->count;
    loader->loaded[loader->count++] = path;
    return true;
}

bool zy_run_program(ZyBytecode *module, const char *path, const char *const *dirs,
                    size_t count, ZyExecError *error)
{
    char *root = realpath(path, NULL);
    if (!root) return zy_exec_error(error, 0, "%s: %s", path, strerror(errno));
    Loader loader = {.dirs = dirs, .dir_count = count, .active = {root}, .depth = 1};
    const char *name = module->chunks[0].fn.name;
    if (strncmp(name, module_prefix, sizeof module_prefix - 1) == 0)
        loader.origin = name + sizeof module_prefix - 1;
    bool ok = zy_vm_run(module, stdout, import_module, &loader, error);
    for (size_t i = 0; i < loader.count; i++) free(loader.loaded[i]);
    free(root);
    return ok;
}
