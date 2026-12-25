#include "vm_internal.h"

#include <stdlib.h>
#include <string.h>

#ifndef ZY_ASYNC_CALLBACK_RESCUE
#error "The execution VM requires the typed callback dispatcher (feature/async 7f1133b)"
#endif

/* A task has one stable address throughout suspension, delivery to multiple
 * waiters and late awaits. Its result belongs to the module's heap. */
typedef struct Task Task;
struct Task {
    ZyObject header;
    ZyGcObject *handle;
    ZyValueTask owner;
    VM *vm;
    Task *next, **link, *awaited;
    ZySignal outcome;
    ZyValue result, cancellation;
    ZyDiagnosticSpan span;
    size_t await_ip;
    ZyExecError error;
    bool interrupted;
};

struct ZyVmLoop {
    ZyEventLoop scheduler;
    Task *children, *current, *root;
    size_t count;
    ZyExecError fatal;
};

static void trace_task(const void *source, ZyVisit visit, void *context)
{
    const Task *task = source;
    if (task->awaited) visit(task->awaited->handle, context);
    zy_gc_trace_value(&task->result, visit, context);
    zy_gc_trace_value(&task->cancellation, visit, context);
}

/* Keep runnable/waiting tasks and unobserved failures. Completed results
 * live on their handles instead of permanently retaining scheduler roots. */
void zy_vm_trace_tasks(const VM *vm, ZyVisit visit, void *context)
{
    trace_task(vm->loop->root, visit, context);
    for (Task *t = vm->loop->children; t; t = t->next) visit(t->handle, context);
    for (size_t i = 0; i < vm->chunks[0].fn.local_count; i++)
        zy_gc_trace_value(&vm->globals[i], visit, context);
}

static void unlink_task(Task *task)
{
    if (!task->link) return;
    *task->link = task->next;
    if (task->next) task->next->link = task->link;
    task->link = NULL;
    task->next = NULL;
}

static Task *task_view(ZyValue value)
{
    if (value.tag != ZY_VALUE_OBJECT || zy_object_kind(value) != ZY_OBJ_TASK) return NULL;
    return zy_gc_data(value.as.object);
}

ZyValueStep zy_vm_await(VM *vm, ZyValue value, ZyDiagnosticSpan span)
{
    Task *task = vm->loop->current;
    task->awaited = task_view(value);
    task->await_ip = vm->ip;
    task->span = span;
    /* A detached owner cannot be passed to the scheduler. Preserve FIFO
     * delivery by yielding once before reading the cached result. */
    if (task->awaited && task->awaited->outcome != ZY_START)
        return (ZyValueStep){ZY_YIELD, NULL, zy_nil()};
    /* NULL is deliberate: the scheduler sends ZY_INVALID_WAIT at the
     * suspended instruction, exactly like a cycle or cancelled dependency. */
    ZyTask *target = task->awaited ? &task->awaited->owner.gc.task : NULL;
    return (ZyValueStep){ZY_AWAIT, target, zy_nil()};
}

bool zy_vm_cancel(VM *vm)
{
    ZyValue *slot = &vm->state.stack[vm->state.top - 1];
    Task *task = task_view(*slot);
    if (!task) return zy_vm_error(vm, ZY_ERROR_TYPE, "cancel expects a task");
    /* A hard zy_cancel would discard the frame before ensure can run. */
    bool requested = !task->interrupted && zy_task_interrupt(&task->owner.gc.task);
    if (requested) task->interrupted = true;
    *slot = zy_logic(requested);
    return true;
}

static ZyValueStep resume(ZyAsyncStack *stack, void *context, ZySignal signal, ZyValue input)
{
    Task *task = context;
    VM *vm = task->vm;
    struct ZyVmLoop *loop = vm->loop;
    size_t first = stack->calls->count - 1;
    loop->current = task;
    vm->fault = zy_nil();
    vm->error = &task->error;
    vm->ip = task->await_ip;
    if (loop->fatal.message[0]) return (ZyValueStep){ZY_ABORT, NULL, zy_nil()};

    if (signal == ZY_START && task->awaited) {
        signal = task->awaited->outcome;
        input = task->awaited->result;
    }
    if (signal == ZY_ERROR && task->awaited) {
        unlink_task(task->awaited); /* the failure has been observed */
        task->error = task->awaited->error;
    }
    task->awaited = NULL;
    ZyAsyncRescueStatus result = zy_vm_dispatch(vm, first, signal, input, task->span);
    if (signal == ZY_CANCEL && task->interrupted && task->cancellation.tag == ZY_VALUE_NIL) {
        /* Only an escaping self-interrupt terminates this task as cancelled.
         * A later cancelled dependency or an error from ensure is distinct. */
        if (result == ZY_ASYNC_RESCUE_HANDLED) task->cancellation = stack->stack[stack->top - 1];
        if (result == ZY_ASYNC_RESCUE_UNHANDLED) task->cancellation = vm->fault;
    }
    if (result == ZY_ASYNC_RESCUE_PASS && signal == ZY_VALUE) {
        /* AWAIT has a validated stack effect of 1 -> 1. */
        if (stack->top >= stack->capacity) {
            zy_exec_error(&loop->fatal, vm->ip, "InternalError: missing await result slot");
            return (ZyValueStep){ZY_ABORT, NULL, zy_nil()};
        }
        stack->stack[stack->top++] = input;
    }
    if (result == ZY_ASYNC_RESCUE_PASS || result == ZY_ASYNC_RESCUE_HANDLED) {
        ZyValueStep step;
        if (zy_vm_run_frames(vm, first, &step)) return step;
    } else if (result == ZY_ASYNC_RESCUE_UNHANDLED && zy_span_valid(task->span)) {
        size_t used = strlen(task->error.message);
        snprintf(task->error.message + used, sizeof task->error.message - used,
                 "\n  at await in %.80s (%u:%u)", stack->calls->frames[first].function->name,
                 task->span.line, task->span.column);
    }

    /* Preserve the diagnostic before discarding nested synchronous calls.
     * The typed adapter owns the last frame and publishes the result before
     * any GC safepoint. Internal failures must never become catchable nil. */
    while (stack->calls->count > first + 1) stack->top = zy_call_leave(stack->calls);
    const ZyFault *fault = zy_fault_view(vm->fault);
    if (!fault) {
        loop->fatal = task->error;
        if (!loop->fatal.message[0])
            zy_exec_error(&loop->fatal, vm->ip, "InternalError: task failed without diagnostic");
        return (ZyValueStep){ZY_ABORT, NULL, zy_nil()};
    }
    if (zy_value_identical(vm->fault, task->cancellation))
        return (ZyValueStep){ZY_ABORT, NULL, zy_nil()};
    return (ZyValueStep){ZY_THROW, NULL, vm->fault};
}

static bool schedule(VM *vm, Task *task)
{
    task->vm = vm;
    task->owner.dispatch_errors_in_callback = true;
    return zy_async_value(&vm->loop->scheduler, &task->owner, &vm->state, resume, task);
}

bool zy_vm_spawn(VM *vm)
{
    struct ZyVmLoop *loop = vm->loop;
    if (loop->count >= ZY_EXEC_MAX_TASKS) {
        vm->state.top = zy_call_leave(&vm->calls);
        return zy_vm_error(vm, ZY_ERROR_RUNTIME, "task limit exceeded");
    }
    ZyGcObject *handle = zy_heap_alloc(vm->module->heap, sizeof(Task), trace_task, NULL);
    Task *task = handle ? zy_gc_data(handle) : NULL;
    if (task) *task = (Task){.header = {ZY_OBJ_TASK}, .handle = handle};
    if (!task || !schedule(vm, task)) {
        /* zy_async_value leaves the initialized call intact on failure. */
        vm->state.top = zy_call_leave(&vm->calls);
        return zy_exec_error(vm->error, vm->ip, "MemoryError: scheduling coroutine");
    }
    task->next = loop->children;
    task->link = &loop->children;
    if (task->next) task->next->link = &task->next;
    loop->children = task;
    loop->count++;
    vm->state.stack[vm->state.top++] = zy_from_object(handle);
    return true;
}

static void finish(struct ZyVmLoop *loop, Task *task)
{
    ZyTask *t = &task->owner.gc.task;
    if (t->state == ZY_READY || t->state == ZY_WAITING) return;
    task->outcome = t->result.signal;
    task->result = task->owner.value;
    task->cancellation = zy_nil();
    if (task->owner.failure && !loop->fatal.message[0]) {
        zy_exec_error(&loop->fatal, task->await_ip, "MemoryError: %s", task->owner.failure);
    }
    /* Typed waiters already received their own copies in zy_finish.
     * A later await reads the same value from this GC-traced task. */
    if (!zy_async_detach(&task->owner) && !loop->fatal.message[0])
        zy_exec_error(&loop->fatal, 0, "InternalError: cannot detach task");
    if (task == loop->root) {
        if (t->state == ZY_FAILED && !loop->fatal.message[0]) loop->fatal = task->error;
    } else {
        loop->count--;
        if (t->state != ZY_FAILED) unlink_task(task);
    }
}

/* Only used on a fatal VM failure or an unhandled module exception. */
static void shutdown_task(Task *task)
{
    if (!task->owner.gc.heap) return;
    zy_cancel(&task->owner.gc.task);
    zy_async_detach(&task->owner);
}

bool zy_vm_run_tasks(VM *vm)
{
    Task root = {0};
    struct ZyVmLoop loop = {.root = &root};
    ZyExecError *output = vm->error;
    size_t count = vm->chunks[0].fn.local_count;
    if (count) {
        vm->globals = malloc(count * sizeof *vm->globals);
        if (!vm->globals) return zy_exec_error(output, 0, "MemoryError: module bindings");
        memcpy(vm->globals, vm->state.stack + 1, count * sizeof *vm->globals);
    }
    vm->loop = &loop;
    if (!schedule(vm, &root)) {
        zy_exec_error(&loop.fatal, 0, "MemoryError: scheduling module");
    } else {
        while (loop.scheduler.ready.head && !loop.fatal.message[0]) {
            loop.current = NULL;
            if (!zy_run_batch(&loop.scheduler, 1) || !loop.current) {
                zy_exec_error(&loop.fatal, 0, "InternalError: cannot resume task");
                break;
            }
            finish(&loop, loop.current);
        }
        if (!loop.fatal.message[0] && (loop.count || root.owner.gc.heap))
            zy_exec_error(&loop.fatal, 0, "InternalError: stalled event loop");
        shutdown_task(&root);
        for (Task *t = loop.children; t; t = t->next) {
            if (!loop.fatal.message[0]) loop.fatal = t->error;
            shutdown_task(t);
        }
    }
    vm->loop = NULL;
    vm->error = output;
    vm->fault = zy_nil();
    free(vm->globals);
    vm->globals = NULL;
    if (output) *output = loop.fatal;
    return !loop.fatal.message[0];
}
