#ifndef ZY_VM_INTERNAL_H
#define ZY_VM_INTERNAL_H

#include "zyron/bytecode.h"
#include "zyron/async_rescue.h"
#include "zyron/closure.h"
#include "zyron/fault.h"
#include "zyron/generator.h"
#include "zyron/umed_adapter.h"

/* Each running function retains its defining module, including when a
 * closure, method, task or generator escapes into a different module. */
typedef struct ZyVmModule ZyVmModule;
typedef struct {
    ZyChunk code; /* first: ZyCallFrame.function points to code.fn */
    ZyVmModule *owner;
    ZyCapture *captures;
} ZyVmChunk;

struct ZyVmModule {
    ZyModuleSource source;
    ZyGcObject *object;
    ZyValue *globals, *constants;
    ZyVmChunk *chunks;
    ZyHandler *handlers;
    bool initialized, scheduled;
};

enum { ZY_VM_IMPORT_DEPTH = 32 };

typedef struct {
    /* First member so the generator callback can recover its owning VM. */
    ZyGeneratorStack generators;
    size_t stream_slots;
    unsigned stream_depth;
    ZyIterStatus stream_status;
    ZyVmModule modules[ZY_EXEC_MAX_MODULES + 1]; /* entry file first */
    ZyVmModule *active[ZY_VM_IMPORT_DEPTH];
    size_t module_count, depth;
    ZyCallStack calls;
    ZyAsyncStack state; /* one live stack descriptor, also used by the scheduler */
    struct ZyVmLoop *loop;
    ZyGcObject *unset; /* internal marker, distinct from a captured nil */
    ZyGcObject *builtins[ZY_BUILTIN_COUNT];
    ZyModuleLoader load;
    ZyImport import_module;
    void *import_context;
    FILE *in, *out;
    ZyExecError *error;
    size_t ip;
    ZyValue fault;
    unsigned hook_depth;
    ZyClass *provisional;
} VM;

bool zy_vm_enter(VM *vm, const ZyChunk *chunk, size_t argc);
bool zy_vm_start(VM *vm, ZyBytecode *code);
bool zy_vm_import(VM *vm, const ZyBytecode *from, const char *name);
bool zy_vm_export(VM *vm, ZyOpcode op, size_t slot, const char *name);
void zy_vm_trace_modules(const VM *vm, ZyVisit visit, void *context);
void zy_vm_free_modules(VM *vm);
bool zy_vm_load_builtin(VM *vm, ZyBuiltin id);
ZyBuiltin zy_vm_builtin(const VM *vm, ZyValue value);
bool zy_vm_call_builtin(VM *vm, ZyBuiltin id, size_t argc);
bool zy_vm_value_error(VM *vm, ZyValueStatus status);
bool zy_vm_length(VM *vm, ZyValue receiver, ZyValue *out);
bool zy_vm_raise(VM *vm, const ZyError *diagnostic);
bool zy_vm_reserve(VM *vm, size_t need);
bool zy_vm_stream(VM *vm, const ZyChunk *chunk, size_t argc);
bool zy_vm_collection(VM *vm, ZyOpcode op, uint32_t argument);
typedef struct ZyCollectionMethod ZyCollectionMethod;
bool zy_vm_bind_collection(VM *vm, ZyOpcode op, size_t slot, const char *name);
const ZyCollectionMethod *zy_vm_collection_method(const ZyClosure *closure);
bool zy_vm_call_collection(VM *vm, const ZyCollectionMethod *method,
                           const ZyClosure *closure, size_t argc);
bool zy_vm_set(VM *vm, size_t argc);
bool zy_vm_advance(VM *vm, ZyValue *item, bool *done);
bool zy_vm_iteration(VM *vm, ZyOpcode op, size_t argument);
bool zy_vm_run_frames(VM *vm, size_t first, ZyValueStep *step);
bool zy_vm_run_tasks(VM *vm);
bool zy_vm_spawn(VM *vm);
bool zy_vm_cancel(VM *vm);
ZyValueStep zy_vm_await(VM *vm, ZyValue value, ZyDiagnosticSpan span);
void zy_vm_trace_tasks(const VM *vm, ZyVisit visit, void *context);
bool zy_vm_location(const ZyValue *location, const char *name, size_t length, ZyDiagnosticSpan *span);
ZyAsyncRescueStatus zy_vm_dispatch(VM *vm, size_t first, ZySignal signal,
                                   ZyValue input, ZyDiagnosticSpan span);
bool zy_vm_error(VM *vm, ZyErrorCode code, const char *format, ...);
bool zy_vm_hook(VM *vm, ZyValue method, ZyValue receiver, ZyValue argument);
bool zy_vm_blueprint(VM *vm, uint32_t argument);
bool zy_vm_prepare_method(VM *vm, size_t argc, const ZyChunk **chunk);
bool zy_vm_attribute(VM *vm, ZyOpcode op, const char *name);

#endif
