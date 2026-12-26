#ifndef ZY_ASYNC_VM_H
#define ZY_ASYNC_VM_H
#include "async.h"
#include "zyron/execution.h"

/* Zero-initialize and keep job, module, stream and import context alive
 * through all waiters. One VM run occupies one event-loop turn.
 * Cancel before dispatch only. No bytecode-level suspension yet. */
typedef struct {
    ZyTask task;
    ZyBytecode *module;
    FILE *out;
    ZyImport importer;
    void *context;
    ZyExecError error;
} ZyVmJob;

static inline ZyStep zy_vm_job_resume(void *ptr, ZyResult input)
{
    ZyVmJob *job = ptr;
    (void)input;
    if (!zy_vm_run(job->module, job->out, job->importer, job->context, &job->error))
        return (ZyStep){ZY_THROW, NULL, &job->error};
    return (ZyStep){ZY_RETURN, NULL, NULL};
}

static inline bool zy_async_vm(ZyEventLoop *loop, ZyVmJob *job)
{
    return job && job->module && job->out &&
        zy_async(loop, &job->task, (ZyCoroutine){zy_vm_job_resume, job});
}
#endif
