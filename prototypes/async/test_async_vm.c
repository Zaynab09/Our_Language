#ifdef NDEBUG
#undef NDEBUG
#endif
#include "async_vm.h"
#include "async_frame.h"
#include "zyron/bytecode.h"
#include <assert.h>

static ZyStep wait_vm(ZyAsyncFrame *frame, ZyResult input)
{
    ZyVmJob *job = frame->context;
    ZyCallFrame *call = zy_call_current(frame->vm->calls);
    if (input.signal == ZY_START) {
        call->ip = 7;
        return zy_await(&job->task);
    }
    assert(call->ip == 7);
    assert(input.signal == job->task.result.signal);
    assert(input.payload == job->task.result.payload);
    return (ZyStep){ZY_RETURN, NULL, job};
}

static void check_vm(const char *output, bool invalid, bool cancel)
{
    static const ZyFunction fn = {.name = "wait_vm"};
    static ZyCallStack calls;
    ZyValue stack[8] = {0};
    uint8_t code[] = {ZY_BC_LOAD_SHOW, ZY_BC_CALL, 0,0,0,0, ZY_BC_POP, ZY_BC_HALT};
    if (invalid) code[0] = 0xff;
    ZyChunk chunk = {.fn = {.name = "<module>"}, .code = code,
                     .size = sizeof code, .capacity = sizeof code};
    ZyBytecode module = {.heap = zy_heap_create(zy_default_allocator()),
                         .chunks = &chunk, .chunk_count = 1};
    ZyVmJob job = {.module = &module, .out = fopen(output, "w+b")};
    assert(module.heap && job.out);
    ZyAsyncStack vm = {module.heap, &calls, stack, 1, 8};
    ZyAsyncFrame frame = {0};
    ZyTask waiter = {0};
    ZyEventLoop loop = {0};
    assert(zy_call_enter(&calls, &fn, 0, &vm.top) == ZY_CALL_OK);
    assert(zy_async_frame(&loop, &waiter, &frame, &vm, wait_vm, &job));
    assert(zy_async_vm(&loop, &job));
    assert(!zy_async_vm(&loop, &job));
    if (cancel) assert(zy_cancel(&job.task));
    assert(zy_gc_collect(module.heap, NULL));
    assert(zy_run(&loop));
    assert(waiter.state == ZY_DONE && waiter.result.payload == &job);
    assert(!calls.count && !vm.top);
    assert(job.task.state == (cancel ? ZY_CANCELLED : invalid ? ZY_FAILED : ZY_DONE));
    if (invalid) assert(job.task.result.payload == &job.error && job.error.message[0]);
    rewind(job.out);
    if (!invalid && !cancel) assert(fgetc(job.out) == '\n');
    assert(fgetc(job.out) == EOF);
    fclose(job.out);
    zy_heap_destroy(module.heap);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    check_vm(argv[1], false, false);
    check_vm(argv[1], true, false);
    check_vm(argv[1], false, true);
    puts("async + VM: 3 cases passed");
}
