#undef NDEBUG /* keep assert active in Release builds */
#include "memory/gc.h"
#include "zyron/suspend.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Throwaway VM: shows how the real one can use handlers. A value is a whole,
 * an error is just the number given to TRIGGER. */
enum {
    CONST, POP, SHOW, JUMP, CALL, RETURN,
    TRIGGER, /* raise the value on top, also at the end of an ensure block */
    PAUSE    /* emit: suspend the frame, then resume it somewhere else */
};

typedef struct {
    ZyFunction info; /* first member: found again from the frame */
    const int *code;
} TestFunction;

typedef struct {
    ZyCallStack calls;
    ZyValue stack[64];
    size_t top;
    ZyHeap *heap;
    char shown[32]; /* one character per SHOW */
    int64_t error;  /* the uncaught one */
} Vm;

static Vm vm;

static void push(int64_t n)
{
    assert(vm.top < 64);
    vm.stack[vm.top++] = (ZyValue){.tag = ZY_VALUE_WHOLE, .as.whole = n};
}

static int64_t pop(void)
{
    assert(vm.top > 0 && vm.stack[vm.top - 1].tag == ZY_VALUE_WHOLE);
    return vm.stack[--vm.top].as.whole;
}

static void pause_and_move(void)
{
    ZyGcObject *paused = zy_frame_suspend(vm.heap, &vm.calls, vm.stack, &vm.top);
    assert(paused != NULL);
    push(-1); /* something else is on the stack now */
    push(-1);
    assert(zy_frame_resume(paused, &vm.calls, vm.stack, &vm.top) == ZY_CALL_OK);
}

/* Runs functions[0]. Returns false when an error was not caught. */
static bool run(const TestFunction *functions)
{
    vm.calls.count = vm.top = 0;
    memset(vm.shown, 0, sizeof vm.shown);
    push(0);
    assert(zy_call_enter(&vm.calls, &functions[0].info, 0, &vm.top) == ZY_CALL_OK);

    while (vm.calls.count > 0) {
        ZyCallFrame *frame = zy_call_current(&vm.calls);
        const int *code = ((const TestFunction *)frame->function)->code;
        int op = code[frame->ip++];
        size_t arg = 0;
        if (op == CONST || op == JUMP || op == CALL || op == SHOW) {
            arg = (size_t)code[frame->ip++];
        }
        switch (op) {
        case CONST: push((int64_t)arg); break;
        case POP: pop(); break;
        case SHOW: vm.shown[strlen(vm.shown)] = (char)arg; break;
        case JUMP: frame->ip = arg; break;
        case CALL:
            push((int64_t)arg);
            assert(zy_call_enter(&vm.calls, &functions[arg].info, 0, &vm.top) == ZY_CALL_OK);
            break;
        case RETURN: {
            int64_t result = pop();
            vm.top = zy_call_leave(&vm.calls);
            push(result);
            break;
        }
        case TRIGGER: {
            int64_t error = pop();
            if (!zy_call_unwind(&vm.calls, 0, &vm.top)) {
                vm.error = error;
                return false;
            }
            push(error);
            break;
        }
        case PAUSE: pause_and_move(); break;
        default: assert(0 && "unknown test opcode");
        }
    }
    return true;
}

#define HANDLERS(...)                                                          \
    (const ZyHandler[]){__VA_ARGS__},                                          \
        sizeof((const ZyHandler[]){__VA_ARGS__}) / sizeof(ZyHandler)

/* func fail(): trigger 7 */
#define FAIL {{"fail", 0, 0, NULL, 0}, (const int[]){CONST, 7, TRIGGER}}

/* LANGUAGE_SPEC.md 12.1, the error comes from two calls deeper:
 * attempt: call(); show A   rescue: show E   ensure: show F */
static void test_rescue_and_ensure(void)
{
    const TestFunction program[] = {
        {{"main", 0, 0, HANDLERS({0, 5, 7, 0}, {0, 10, 15, 0})},
         (const int[]){CALL, 1, POP, SHOW, 'A', JUMP, 10, /* attempt */
                       POP, SHOW, 'E',                    /* 7: rescue */
                       SHOW, 'F', CONST, 0, RETURN,       /* 10: ensure */
                       SHOW, 'F', TRIGGER}},              /* 15: ensure, error */
        {{"middle", 0, 3, NULL, 0}, (const int[]){CONST, 5, CALL, 2, RETURN}},
        FAIL,
    };
    assert(run(program));
    assert(strcmp(vm.shown, "EF") == 0);
    assert(vm.calls.count == 0 && vm.top == 1);
}

/* attempt: middle()   ensure: show F, without rescue: the error goes on. */
static void test_ensure_without_rescue(void)
{
    const TestFunction program[] = {
        {{"main", 0, 0, HANDLERS({0, 2, 5, 0})},
         (const int[]){CALL, 1, CONST, 0, RETURN, POP, SHOW, 'E', CONST, 0, RETURN}},
        {{"middle", 0, 0, HANDLERS({0, 2, 3, 0})},
         (const int[]){CALL, 2, RETURN, SHOW, 'F', TRIGGER}},
        FAIL,
    };
    assert(run(program));
    assert(strcmp(vm.shown, "FE") == 0);
}

/* attempt: give 5   ensure: show F, in a loop that keeps an iterator (9).
 * The compiler copies ensure before RETURN, outside of the protected range. */
static void test_ensure_before_give(void)
{
    const TestFunction program[] = {
        {{"main", 0, 0, NULL, 0}, (const int[]){CALL, 1, TRIGGER}},
        {{"f", 0, 0, HANDLERS({2, 4, 7, 1})},
         (const int[]){CONST, 9, CONST, 5, SHOW, 'F', RETURN, SHOW, 'X', TRIGGER}},
    };
    assert(!run(program));
    assert(strcmp(vm.shown, "F") == 0 && vm.error == 5);
}

/* attempt: trigger 7   ensure: trigger 8. The caller sees 8. */
static void test_error_in_ensure_replaces(void)
{
    const TestFunction program[] = {
        {{"main", 0, 0, NULL, 0}, (const int[]){CALL, 1, RETURN}},
        {{"f", 0, 0, HANDLERS({0, 3, 3, 0})},
         (const int[]){CONST, 7, TRIGGER, SHOW, 'F', CONST, 8, TRIGGER, TRIGGER}},
    };
    assert(!run(program));
    assert(strcmp(vm.shown, "F") == 0 && vm.error == 8);
}

/* The inner rescue takes the error, a new one from it goes to the outer. */
static void test_nested_attempts(void)
{
    const TestFunction program[] = {
        {{"main", 0, 0, HANDLERS({0, 2, 3, 0}, {0, 9, 9, 0})},
         (const int[]){CALL, 1, POP, POP, SHOW, 'I', CONST, 8, TRIGGER,
                       SHOW, 'O', RETURN}},
        FAIL,
    };
    assert(run(program));
    assert(strcmp(vm.shown, "IO") == 0);
    assert(vm.stack[0].as.whole == 8);
}

/* A loop variable's iterator stays, an unfinished expression is dropped. */
static void test_depth_and_range(void)
{
    static ZyCallStack calls;
    const ZyFunction f = {"f", 0, 2, HANDLERS({4, 8, 20, 1})};
    const ZyFunction g = {"g", 0, 1, NULL, 0};
    size_t top = 1;
    assert(zy_call_enter(&calls, &f, 0, &top) == ZY_CALL_OK && top == 3);
    top += 3; /* iterator and two operands */

    /* ip is after the instruction: 4 ended before the block, 9 is behind it. */
    calls.frames[0].ip = 4;
    assert(!zy_call_unwind(&calls, 0, &top));
    calls.frames[0].ip = 9;
    assert(!zy_call_unwind(&calls, 0, &top));
    assert(calls.count == 1 && top == 6 && calls.frames[0].ip == 9);

    calls.frames[0].ip = 8; /* the last instruction of the block */
    top++;
    assert(zy_call_enter(&calls, &g, 0, &top) == ZY_CALL_OK);
    calls.frames[1].ip = 6; /* fits the range of f, but belongs to g */
    size_t deep = top;
    assert(!zy_call_unwind(&calls, 1, &top)); /* a coroutine stops here */
    assert(calls.count == 2 && top == deep && calls.frames[0].ip == 8);

    assert(zy_call_unwind(&calls, 0, &top));
    assert(calls.count == 1 && calls.frames[0].ip == 20);
    assert(top == 4); /* callee, two locals, iterator */
}

static void test_uncaught_changes_nothing(void)
{
    const TestFunction program[] = {
        {{"main", 0, 0, NULL, 0}, (const int[]){CALL, 1, RETURN}},
        {{"middle", 0, 0, NULL, 0}, (const int[]){CALL, 2, RETURN}},
        FAIL,
    };
    assert(!run(program) && vm.error == 7);
    /* All frames are still there for the traceback. */
    assert(vm.calls.count == 3 && vm.calls.frames[1].ip == 2);
    assert(strcmp(zy_call_current(&vm.calls)->function->name, "fail") == 0);
}

/* attempt: emit 0; trigger 7   rescue: show E. The frame moves in between. */
static void test_handler_survives_pause(void)
{
    const TestFunction program[] = {
        {{"main", 0, 1, HANDLERS({2, 6, 6, 1})},
         (const int[]){CONST, 9, PAUSE, CONST, 7, TRIGGER,
                       SHOW, 'E', PAUSE, POP, RETURN}},
    };
    vm.heap = zy_heap_create(zy_default_allocator());
    assert(vm.heap != NULL);
    assert(run(program));
    assert(strcmp(vm.shown, "E") == 0);
    assert(vm.stack[vm.top - 1].as.whole == 9);
    zy_heap_destroy(vm.heap);
}

int main(void)
{
    test_rescue_and_ensure();
    test_ensure_without_rescue();
    test_ensure_before_give();
    test_error_in_ensure_replaces();
    test_nested_attempts();
    test_depth_and_range();
    test_uncaught_changes_nothing();
    test_handler_survives_pause();
    puts("unwind: 8 tests passed");
    return 0;
}
