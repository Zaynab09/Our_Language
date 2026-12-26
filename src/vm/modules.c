#include "vm_internal.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    ZyObject header;
    ZyVmModule *owner;
} ModuleValue;

static bool module_object(VM *vm, ZyVmModule *unit)
{
    if (unit->object) return true;
    ZyGcObject *object = zy_heap_alloc(vm->state.heap, sizeof(ModuleValue), NULL, NULL);
    if (!object) return zy_vm_error(vm, ZY_ERROR_MEMORY, "creating module");
    ModuleValue *value = zy_gc_data(object);
    *value = (ModuleValue){.header.kind = ZY_OBJ_MODULE, .owner = unit};
    unit->object = object;
    return true;
}

/* Module bindings stay live when their initializing frames have returned,
 * and while a task or a generator that can reference them is suspended. */
void zy_vm_trace_modules(const VM *vm, ZyVisit visit, void *context)
{
    for (size_t i = 0; i < vm->module_count; i++) {
        const ZyVmModule *unit = &vm->modules[i];
        if (unit->object) visit(unit->object, context);
        const ZyBytecode *source = unit->source.code;
        if (!source) continue; /* opaque handle from the original ZyImport API */
        for (size_t j = 0; j < source->chunks[0].fn.local_count; j++)
            zy_gc_trace_value(&unit->globals[j], visit, context);
        if (unit->constants != source->constants) {
            for (size_t j = 0; j < source->constant_count; j++)
                zy_gc_trace_value(&unit->constants[j], visit, context);
        }
    }
}

static void release_module(ZyVmModule *unit)
{
    const ZyBytecode *source = unit->source.code;
    if (!source) return;
    if (unit->chunks) {
        for (size_t i = 0; i < source->chunk_count; i++) free(unit->chunks[i].captures);
    }
    if (unit->constants != source->constants) free(unit->constants);
    free(unit->chunks);
    free(unit->handlers);
    free(unit->globals);
    *unit = (ZyVmModule){0};
}

void zy_vm_free_modules(VM *vm)
{
    for (size_t i = 0; i < vm->module_count; i++) release_module(&vm->modules[i]);
}

/* Imported bytecode can own a separate heap. Only immutable scalars and
 * text occur in a validated pool. Recreate text once on the running heap
 * so no object reference ever crosses heap boundaries. */
static bool prepare_constants(VM *vm, ZyVmModule *unit)
{
    const ZyBytecode *source = unit->source.code;
    if (source->heap == vm->state.heap || !source->constant_count) {
        unit->constants = source->constants;
        return true;
    }
    unit->constants = malloc(source->constant_count * sizeof *unit->constants);
    if (!unit->constants) return false;
    for (size_t i = 0; i < source->constant_count; i++) {
        ZyValue value = source->constants[i];
        if (zy_is_text(value)) {
            const ZyText *text = zy_text_view(value);
            if (zy_text_new(vm->state.heap, text->bytes, text->length, &value) != ZY_VAL_OK)
                return false;
        }
        unit->constants[i] = value;
    }
    return true;
}

/* Per-run function descriptors retain their code owner, captures and
 * rescue tables. Later handlers are searched first so inner rescues win. */
static bool prepare_module(VM *vm, ZyVmModule *unit, ZyModuleSource source)
{
    unit->source = source;
    const ZyBytecode *code = source.code;
    size_t globals = code->chunks[0].fn.local_count;
    if (globals) unit->globals = calloc(globals, sizeof *unit->globals);
    unit->chunks = calloc(code->chunk_count, sizeof *unit->chunks);
    if (!unit->chunks || (globals && !unit->globals) || !prepare_constants(vm, unit)) goto oom;
    size_t count = 0;
    for (size_t i = 0; i < code->chunk_count; i++) {
        const ZyChunk *chunk = &code->chunks[i];
        count += chunk->rescue_count;
        /* An imported function may be the first async call in the entry
         * script, even when the script defines no async functions itself. */
        if (chunk->has_await || chunk->is_async || (vm->load && chunk->has_import && !vm->depth))
            unit->scheduled = true;
    }
    if (count) {
        unit->handlers = malloc(count * sizeof *unit->handlers);
        if (!unit->handlers) goto oom;
    }
    for (size_t i = 0; i < code->chunk_count; i++) {
        ZyVmChunk *function = &unit->chunks[i];
        function->owner = unit;
        function->code = code->chunks[i];
        ZyChunk *chunk = &function->code;
        ZyInstruction ins;
        if (chunk->capture_count) {
            function->captures = malloc(chunk->capture_count * sizeof *function->captures);
            if (!function->captures) goto oom;
            size_t ip = 0;
            for (size_t j = 0; j < chunk->capture_count; j++) {
                zy_decode(chunk, ip, &ins);
                function->captures[j] = (ZyCapture){(int)ins.argument, ins.op == ZY_BC_CAPTURE_LOCAL};
                ip = ins.next;
            }
        }
        if (!chunk->rescue_count) continue;
        for (size_t ip = chunk->entry; ip < chunk->size; ip = ins.next) {
            zy_decode(chunk, ip, &ins);
            if (ins.op == ZY_BC_ATTEMPT) {
                unit->handlers[--count] = (ZyHandler){
                    .start = ins.next, .end = ins.argument, .target = ins.argument
                };
            }
        }
        chunk->fn.handlers = unit->handlers + count;
        chunk->fn.handler_count = chunk->rescue_count;
    }
    vm->module_count++;
    return true;
oom:
    release_module(unit);
    return zy_exec_error(vm->error, vm->ip, "MemoryError: preparing module");
}

static bool initialize(VM *vm, ZyVmModule *unit)
{
    size_t first = vm->calls.count, top = vm->state.top, ip = vm->ip;
    const ZyChunk *entry = &unit->chunks[0].code;
    if (!zy_vm_reserve(vm, top + 1)) return false;
    for (size_t i = 0; i < entry->fn.local_count; i++)
        unit->globals[i] = zy_from_object(vm->unset);
    vm->active[vm->depth++] = unit;
    vm->state.stack[vm->state.top++] = zy_nil();
    bool ok = zy_vm_enter(vm, entry, 0) &&
              (unit->scheduled ? zy_vm_run_tasks(vm) : zy_vm_run_frames(vm, first, NULL));
    vm->depth--;
    vm->calls.count = first;
    vm->state.top = top;
    vm->ip = ip;
    unit->initialized = ok;
    return ok;
}

bool zy_vm_start(VM *vm, ZyBytecode *code)
{
    vm->unset = zy_cell_new(vm->state.heap, zy_nil());
    if (!vm->unset) return zy_exec_error(vm->error, 0, "MemoryError: local sentinel");
    return prepare_module(vm, vm->modules, (ZyModuleSource){.code = code}) &&
           initialize(vm, vm->modules);
}

static bool report_cycle(VM *vm, size_t first, const char *path)
{
    char chain[ZY_ERROR_MESSAGE_CAPACITY] = {0};
    size_t used = 0;
    for (size_t i = first; i <= vm->depth; i++) {
        const char *file = i == first || i == vm->depth ? path : vm->active[i]->source.path;
        const char *slash = strrchr(file, '/');
        const char *name = slash ? slash + 1 : file;
        size_t n = strcspn(name, ".");
        int written = snprintf(chain + used, sizeof chain - used, "%s%.*s",
                               i == first ? "" : " -> ", (int)(n > 100 ? 100 : n), name);
        if (written < 0 || (size_t)written >= sizeof chain - used) break;
        used += (size_t)written;
    }
    return zy_vm_error(vm, ZY_ERROR_MODULE, "cyclic import: %s", chain);
}

static bool import_failure(VM *vm, const char *name, const ZyExecError *error)
{
    const char *message = error->message;
    const char prefix[] = "ImportError: ";
    if (!strncmp(message, prefix, sizeof prefix - 1)) message += sizeof prefix - 1;
    return zy_vm_error(vm, ZY_ERROR_MODULE, "%s", *message ? message : name);
}

static bool linked_import(VM *vm, const ZyBytecode *from, const char *name, ZyVmModule **out)
{
    ZyModuleSource source = {0};
    ZyExecError failure = {0};
    if (!vm->load(vm->import_context, from, name, &source, &failure))
        return import_failure(vm, name, &failure);
    if (!source.code || !source.path)
        return zy_vm_error(vm, ZY_ERROR_MODULE, "loader returned an invalid module for %s", name);
    for (size_t i = 0; i < vm->depth; i++)
        if (vm->active[i]->source.code == source.code) return report_cycle(vm, i, source.path);
    size_t id = 0;
    while (id < vm->module_count && vm->modules[id].source.code != source.code) id++;
    if (id > ZY_EXEC_MAX_MODULES)
        return zy_vm_error(vm, ZY_ERROR_MODULE, "module limit reached at '%s'", name);
    ZyVmModule *unit = &vm->modules[id];
    if (!unit->initialized) {
        if (vm->depth == ZY_VM_IMPORT_DEPTH)
            return zy_vm_error(vm, ZY_ERROR_MODULE, "module depth limit reached at '%s'", name);
        if (id == vm->module_count) {
            if (!zy_validate(source.code, &failure)) return import_failure(vm, name, &failure);
            if (!prepare_module(vm, unit, source)) return false;
        }
        if (!module_object(vm, unit)) return false;
        /* No binding is published until the module body succeeds. A
         * rescued failure can retry initialization with fresh globals. */
        ZyExecError *outer = vm->error;
        vm->error = &failure;
        bool ok = initialize(vm, unit);
        vm->error = outer;
        if (!ok) {
            vm->fault = zy_nil();
            return import_failure(vm, name, &failure);
        }
    }
    *out = unit;
    return true;
}

bool zy_vm_import(VM *vm, const ZyBytecode *from, const char *name)
{
    ZyVmModule *unit = NULL;
    if (vm->load) {
        if (!linked_import(vm, from, name, &unit)) return false;
    } else {
        /* Existing embedders supply already-initialized opaque modules. */
        if (!vm->import_module) return zy_vm_error(vm, ZY_ERROR_MODULE, "no loader for %s", name);
        size_t id = ZY_EXEC_MAX_MODULES;
        ZyExecError failure = {0};
        if (!vm->import_module(vm->import_context, name, &id, &failure))
            return import_failure(vm, name, &failure);
        if (id >= ZY_EXEC_MAX_MODULES)
            return zy_exec_error(vm->error, vm->ip, "ImportError: invalid module ID");
        unit = &vm->modules[id + 1];
        if (!module_object(vm, unit)) return false;
        if (vm->module_count < id + 2) vm->module_count = id + 2;
    }
    vm->state.stack[vm->state.top++] = zy_from_object(unit->object);
    return true;
}

bool zy_vm_export(VM *vm, ZyOpcode op, size_t slot, const char *name)
{
    if (op == ZY_BC_SET_ATTR)
        return zy_vm_error(vm, ZY_ERROR_ATTRIBUTE, "module bindings are read-only");
    const ModuleValue *value = zy_gc_data(vm->state.stack[slot].as.object);
    const ZyVmModule *unit = value->owner;
    const ZyBytecode *code = unit->source.code;
    size_t low = 0, high = code ? code->export_count : 0;
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        const ZyExport *entry = &code->exports[mid];
        int order = strcmp(name, entry->name);
        if (order < 0) high = mid;
        else if (order > 0) low = mid + 1;
        else {
            ZyValue result = unit->globals[entry->slot];
            if (result.tag == ZY_VALUE_OBJECT && result.as.object == vm->unset)
                return zy_vm_error(vm, ZY_ERROR_NAME, "uninitialized module binding '%.100s'", name);
            vm->state.stack[slot] = result;
            return true;
        }
    }
    return zy_vm_error(vm, ZY_ERROR_ATTRIBUTE, "module has no attribute '%.100s'", name);
}
