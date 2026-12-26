#include "zyron/execution.h"
#include "memory/gc.h"

#include <assert.h>
#include <string.h>

typedef struct {
    ZyBytecode *entry, *library;
    size_t requests;
} Programs;

static ZyBytecode *compile(const char *source)
{
    ZyExecError error = {0};
    ZyBytecode *code = zy_compile_source(source, strlen(source), &error);
    if (!code) fprintf(stderr, "%s\n", error.message);
    assert(code && zy_gc_collect(code->heap, NULL));
    return code;
}

static bool resolve(void *context, const ZyBytecode *from, const char *name,
                    ZyModuleSource *result, ZyExecError *error)
{
    Programs *programs = context;
    assert(from == programs->entry);
    programs->requests++;
    if (strcmp(name, "people") && strcmp(name, "alias"))
        return zy_exec_error(error, 0, "missing %s", name);
    *result = (ZyModuleSource){programs->library, "people.zy"};
    return true;
}

static void execute(Programs *programs, const char *input, const char *expected, const char *failure)
{
    size_t before = zy_heap_count(programs->entry->heap);
    size_t other = zy_heap_count(programs->library->heap);
    FILE *in = tmpfile(), *out = tmpfile();
    assert(in && out && fputs(input, in) != EOF);
    rewind(in);
    ZyExecError error = {0};
    bool ok = zy_vm_execute(programs->entry, in, out, resolve, programs, &error);
    bool matched = failure ? !ok && strstr(error.message, failure) : ok;
    if (!matched) fprintf(stderr, "expected %s, got %s\n", failure ? failure : "success",
                          ok ? "success" : error.message);
    assert(matched);
    rewind(out);
    char bytes[256];
    size_t count = fread(bytes, 1, sizeof bytes, out);
    assert(feof(out) && count == strlen(expected) && !memcmp(bytes, expected, count));
    fclose(in);
    fclose(out);
    assert(zy_gc_collect(programs->entry->heap, NULL));
    assert(zy_gc_collect(programs->library->heap, NULL));
    assert(zy_heap_count(programs->entry->heap) == before);
    assert(zy_heap_count(programs->library->heap) == other);
}

static void repeated_runs(void)
{
    Programs programs = {
        .entry = compile(
            "prefix = 10\nuse people\nuse alias\n"
            "f = people.reader(alias.User(input(\"Name: \")))\n"
            "show(people == alias, f(), prefix, people.step(), alias.step())\n"),
        .library = compile(
            "show(\"init\")\nprefix = \"Hello \"\nstate = {\"count\": 0}\n"
            "func step():\n    state[\"count\"] += 1\n    give state[\"count\"]\n"
            "blueprint User:\n    func init(this, name):\n        this.name = name\n"
            "func reader(user):\n    func read():\n        give prefix + user.name\n"
            "    give read\n")
    };
    execute(&programs, "Ali\n", "init\nName: true Hello Ali 10 1 2\n", NULL);
    execute(&programs, "Ж🙂\r\n", "init\nName: true Hello Ж🙂 10 1 2\n", NULL);
    execute(&programs, "", "init\nName: ", "EOFError");
    assert(programs.requests == 6);
    /* Corruption of a dependency must be caught before its first show. */
    uint32_t saved = programs.library->exports[0].slot;
    programs.library->exports[0].slot = UINT32_MAX;
    execute(&programs, "Ali", "", "ImportError: BytecodeError");
    programs.library->exports[0].slot = saved;
    execute(&programs, "Ali", "init\nName: true Hello Ali 10 1 2\n", NULL);
    zy_bytecode_free(programs.entry);
    zy_bytecode_free(programs.library);
}

static void failures(void)
{
    Programs programs = {
        .entry = compile("attempt:\n    use people\nrescue:\n    show(\"retry\")\nuse alias\n"),
        .library = compile("show(\"start\")\ntrigger \"failed\"\n")
    };
    execute(&programs, "", "start\nretry\nstart\n", "ImportError: RuntimeError: failed");
    zy_bytecode_free(programs.library);
    zy_bytecode_free(programs.entry);

    programs.entry = compile("use people\nshow(people.unset)\n");
    programs.library = compile("when false:\n    unset = nil\n");
    execute(&programs, "", "", "NameError: uninitialized module binding");
    zy_bytecode_free(programs.library);
    zy_bytecode_free(programs.entry);
}

int main(void)
{
    repeated_runs();
    failures();
    return 0;
}
