#ifndef ZY_VM_INTERNAL_H
#define ZY_VM_INTERNAL_H

#include "zyron/bytecode.h"
#include "zyron/async_rescue.h"
#include "zyron/closure.h"
#include "zyron/fault.h"
#include "zyron/generator.h"
#include "zyron/umed_adapter.h"

typedef struct {
    /* First member so the generator callback can recover its owning VM. */
    ZyGeneratorStack generators;
    size_t stream_slots;
    unsigned stream_depth;
    ZyIterStatus stream_status;
    ZyBytecode *module;
    ZyChunk *chunks;
    ZyHandler *handlers;
    ZyCallStack calls;
    ZyAsyncStack state; /* one live stack descriptor, also used by the scheduler */
    struct ZyVmLoop *loop;
    ZyValue *globals; /* shared even while the module's frame is suspended */
    ZyGcObject *unset; /* internal marker, distinct from a captured nil */
    ZyCapture **captures; /* per-run descriptors decoded from function prefixes */
    ZyGcObject *show;
    ZyGcObject *input;
    ZyGcObject *imports[ZY_EXEC_MAX_MODULES];
    ZyImport import_module;
    void *import_context;
    FILE *out;
    ZyExecError *error;
    size_t ip;
    ZyValue fault;
    unsigned hook_depth;
    ZyClass *provisional;
} VM;

bool zy_vm_raise(VM *vm, const ZyError *diagnostic);
bool zy_vm_reserve(VM *vm, size_t need);
bool zy_vm_stream(VM *vm, const ZyChunk *chunk, size_t argc);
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
bool zy_vm_attribute(VM *vm, ZyOpcode op, const char *name);

#endif
