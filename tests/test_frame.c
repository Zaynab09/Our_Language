#undef NDEBUG /* keep assert active in Release builds */
#include "zyron/frame.h"

#include <assert.h>
#include <stdio.h>

/* Throwaway VM over ints: only proves the frame contract until the real VM. */
enum { CONST, LOCAL, STORE, ADD, SUB, MUL, JUMP_IF_POSITIVE, CALL, RETURN };

typedef struct {
    ZyFunction info;
    const int *code;
} TestFunction;

static ZyCallStatus run(const TestFunction *functions, int callee,
                        const int *args, size_t argc, int *result)
{
    static int stack[8 * ZY_FRAMES_MAX];
    static ZyCallStack calls;
    size_t top = 0;
    calls.count = 0;

    stack[top++] = callee;
    for (size_t i = 0; i < argc; i++) {
        stack[top++] = args[i];
    }
    ZyCallStatus status = zy_call_enter(&calls, &functions[callee].info, argc, &top);

    while (status == ZY_CALL_OK && calls.count > 0) {
        ZyCallFrame *frame = zy_call_current(&calls);
        const int *code = functions[stack[frame->base - 1]].code;
        int op = code[frame->ip++];
        switch (op) {
        case CONST: stack[top++] = code[frame->ip++]; break;
        case LOCAL: stack[top] = stack[frame->base + (size_t)code[frame->ip++]]; top++; break;
        case STORE: stack[frame->base + (size_t)code[frame->ip++]] = stack[--top]; break;
        case ADD: top--; stack[top - 1] += stack[top]; break;
        case SUB: top--; stack[top - 1] -= stack[top]; break;
        case MUL: top--; stack[top - 1] *= stack[top]; break;
        case JUMP_IF_POSITIVE: {
            size_t target = (size_t)code[frame->ip++];
            if (stack[--top] > 0) {
                frame->ip = target;
            }
            break;
        }
        case CALL: {
            size_t count = (size_t)code[frame->ip++];
            int target = stack[top - count - 1];
            status = zy_call_enter(&calls, &functions[target].info, count, &top);
            break;
        }
        case RETURN: {
            int value = stack[top - 1];
            top = zy_call_leave(&calls);
            stack[top++] = value;
            break;
        }
        default: assert(0 && "unknown test opcode");
        }
    }
    if (status == ZY_CALL_OK) {
        assert(top == 1); /* the call left exactly one value */
        *result = stack[0];
    }
    return status;
}

enum { F_ADD, F_FACTORIAL, F_NESTED, F_FOREVER, F_BAD_CALL };

static const TestFunction functions[] = {
    /* func add(a, b): give a + b */
    [F_ADD] = {{"add", 2, 2, NULL, 0}, (const int[]){LOCAL, 0, LOCAL, 1, ADD, RETURN}},
    /* func factorial(n): when n <= 1: give 1; give n * factorial(n - 1) */
    [F_FACTORIAL] = {{"factorial", 1, 1, NULL, 0},
        (const int[]){LOCAL, 0, CONST, 1, SUB, JUMP_IF_POSITIVE, 10, CONST, 1, RETURN,
                      LOCAL, 0, CONST, F_FACTORIAL, LOCAL, 0, CONST, 1, SUB, CALL, 1,
                      MUL, RETURN}},
    /* func nested(a): t = a * 10; r = add(a, 1); give t + r */
    [F_NESTED] = {{"nested", 1, 3, NULL, 0},
        (const int[]){LOCAL, 0, CONST, 10, MUL, STORE, 1,
                      CONST, F_ADD, LOCAL, 0, CONST, 1, CALL, 2, STORE, 2,
                      LOCAL, 1, LOCAL, 2, ADD, RETURN}},
    /* func forever(): give forever() */
    [F_FOREVER] = {{"forever", 0, 0, NULL, 0},
        (const int[]){CONST, F_FOREVER, CALL, 0, RETURN}},
    /* func bad_call(): give add(1) */
    [F_BAD_CALL] = {{"bad_call", 0, 0, NULL, 0},
        (const int[]){CONST, F_ADD, CONST, 1, CALL, 1, RETURN}},
};

static void test_enter_and_leave(void)
{
    static ZyCallStack calls;
    const ZyFunction f = {"f", 2, 5, NULL, 0};
    assert(zy_call_current(&calls) == NULL);

    size_t top = 10; /* callee at 7, arguments at 8 and 9 */
    assert(zy_call_enter(&calls, &f, 2, &top) == ZY_CALL_OK);
    assert(zy_call_current(&calls)->function == &f);
    assert(zy_call_current(&calls)->base == 8);
    assert(zy_call_current(&calls)->ip == 0);
    assert(top == 13);

    /* A failed call changes nothing. */
    assert(zy_call_enter(&calls, &f, 1, &top) == ZY_CALL_BAD_ARGC);
    assert(zy_call_enter(&calls, &f, 3, &top) == ZY_CALL_BAD_ARGC);
    assert(calls.count == 1 && top == 13);

    assert(zy_call_leave(&calls) == 7);
    assert(zy_call_current(&calls) == NULL);
}

static void test_calls(void)
{
    int result = 0;
    assert(run(functions, F_ADD, (int[]){10, 20}, 2, &result) == ZY_CALL_OK);
    assert(result == 30);
    assert(run(functions, F_NESTED, (int[]){4}, 1, &result) == ZY_CALL_OK);
    assert(result == 45); /* locals survive the inner call: 40 + 5 */
}

static void test_recursion(void)
{
    int result = 0;
    assert(run(functions, F_FACTORIAL, (int[]){1}, 1, &result) == ZY_CALL_OK);
    assert(result == 1);
    assert(run(functions, F_FACTORIAL, (int[]){5}, 1, &result) == ZY_CALL_OK);
    assert(result == 120);
}

static void test_errors(void)
{
    int result = -7;
    assert(run(functions, F_ADD, (int[]){1}, 1, &result) == ZY_CALL_BAD_ARGC);
    assert(run(functions, F_BAD_CALL, NULL, 0, &result) == ZY_CALL_BAD_ARGC);
    assert(run(functions, F_FOREVER, NULL, 0, &result) == ZY_CALL_TOO_DEEP);
    assert(result == -7);
}

int main(void)
{
    test_enter_and_leave();
    test_calls();
    test_recursion();
    test_errors();
    puts("frame: 4 tests passed");
    return 0;
}
