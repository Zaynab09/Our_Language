#ifndef ZY_VM_INTERNAL_H
#define ZY_VM_INTERNAL_H

#include "zyron/bytecode.h"
#include "zyron/async_rescue.h"
#include "zyron/closure.h"
#include "zyron/fault.h"
#include "zyron/umed_adapter.h"

typedef struct {
    ZyBytecode *module;
    ZyChunk *chunks;
    ZyHandler *handlers;
    ZyCallStack calls;
    ZyAsyncStack state; /* one live stack descriptor, also used by the scheduler */
    ZyGcObject *unset; /* internal marker, distinct from a captured nil */
    ZyCapture **captures; /* per-run descriptors decoded from function prefixes */
    ZyGcObject *show;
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
ZyAsyncRescueStatus zy_vm_dispatch(VM *vm, size_t first, ZySignal signal,
                                   ZyValue input, ZyDiagnosticSpan span);
bool zy_vm_error(VM *vm, ZyErrorCode code, const char *format, ...);
bool zy_vm_hook(VM *vm, ZyValue method, ZyValue receiver, ZyValue argument);
bool zy_vm_blueprint(VM *vm, uint32_t argument);
bool zy_vm_attribute(VM *vm, ZyOpcode op, const char *name);

#endif
