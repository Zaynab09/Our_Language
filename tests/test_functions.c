#undef NDEBUG /* keep assert active in Release builds */
#include "memory/gc.h"
#include "zyron/closure.h"

#include <assert.h>
#include <stdio.h>

/* Throwaway VM: proves that frames, cells and closures work together until the
 * real VM exists. It collects garbage before every instruction. */
enum {
    CONST, LOCAL, STORE, POP, SUB, MUL, JUMP_IF_POSITIVE, SHOW, CALL, RETURN,
    BOX,      /* move a local slot into a new cell */
    CELL_GET, /* read a captured local through its cell */
    CELL_SET,
    OUTER_GET, /* read a variable of an enclosing function */
    CLOSURE    /* create a closure of functions[n] */
};

typedef struct {
    ZyFunction info; /* first member: closures point here */
    const ZyCapture *captures;
    size_t capture_count;
    const int *code;
} TestFunction;

enum { STACK_MAX = 256, SHOWN_MAX = 8 };

typedef struct {
    ZyValue stack[STACK_MAX];
    size_t top;
    ZyCallStack calls;
    int64_t shown[SHOWN_MAX];
    size_t shown_count;
} Vm;

static void trace_vm(const void *data, ZyVisit visit, void *context)
{
    const Vm *vm = data;
    for (size_t i = 0; i < vm->top; i++) {
        if (vm->stack[i].tag == ZY_VALUE_OBJECT) {
            visit(vm->stack[i].as.object, context);
        }
    }
}

static void push(Vm *vm, ZyValue value)
{
    assert(vm->top < STACK_MAX);
    vm->stack[vm->top++] = value;
}

static ZyValue pop(Vm *vm)
{
    assert(vm->top > 0);
    return vm->stack[--vm->top];
}

static ZyValue whole(int64_t n)
{
    return (ZyValue){.tag = ZY_VALUE_WHOLE, .as.whole = n};
}

static int64_t pop_whole(Vm *vm)
{
    ZyValue value = pop(vm);
    assert(value.tag == ZY_VALUE_WHOLE);
    return value.as.whole;
}

static ZyValue object(ZyGcObject *o)
{
    assert(o != NULL);
    return (ZyValue){.tag = ZY_VALUE_OBJECT, .as.object = o};
}

static void *data_of(ZyValue value)
{
    assert(value.tag == ZY_VALUE_OBJECT);
    return zy_gc_data(value.as.object);
}

static ZyCallStatus call(Vm *vm, size_t argc)
{
    const ZyClosure *callee = data_of(vm->stack[vm->top - argc - 1]);
    size_t old_top = vm->top;
    ZyCallStatus status =
        zy_call_enter(&vm->calls, callee->function, argc, &vm->top);
    assert(vm->top <= STACK_MAX);
    for (size_t i = old_top; i < vm->top; i++) {
        vm->stack[i] = (ZyValue){.tag = ZY_VALUE_NIL};
    }
    return status;
}

static ZyCallStatus run(const TestFunction *functions, Vm *vm)
{
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    assert(heap != NULL);
    vm->top = vm->calls.count = vm->shown_count = 0;
    assert(zy_gc_add_source(heap, vm, trace_vm));

    /* functions[0] is the program itself. */
    push(vm, object(zy_closure_new(heap, &functions[0].info, NULL, 0, NULL, NULL)));
    ZyCallStatus status = call(vm, 0);

    while (status == ZY_CALL_OK && vm->calls.count > 0) {
        assert(zy_gc_collect(heap, NULL));
        ZyCallFrame *frame = zy_call_current(&vm->calls);
        ZyValue *locals = &vm->stack[frame->base];
        const ZyClosure *closure = data_of(vm->stack[frame->base - 1]);
        const int *code = ((const TestFunction *)closure->function)->code;

        int op = code[frame->ip++];
        size_t arg = 0;
        if (op != POP && op != SUB && op != MUL && op != SHOW && op != RETURN) {
            arg = (size_t)code[frame->ip++];
        }
        switch (op) {
        case CONST: push(vm, whole((int64_t)arg)); break;
        case LOCAL: push(vm, locals[arg]); break;
        case STORE: locals[arg] = pop(vm); break;
        case POP: pop(vm); break;
        case SUB: { int64_t b = pop_whole(vm); push(vm, whole(pop_whole(vm) - b)); break; }
        case MUL: { int64_t b = pop_whole(vm); push(vm, whole(pop_whole(vm) * b)); break; }
        case JUMP_IF_POSITIVE:
            if (pop_whole(vm) > 0) {
                frame->ip = arg;
            }
            break;
        case SHOW:
            assert(vm->shown_count < SHOWN_MAX);
            vm->shown[vm->shown_count++] = pop_whole(vm);
            break;
        case CALL: status = call(vm, arg); break;
        case RETURN: {
            ZyValue result = pop(vm);
            vm->top = zy_call_leave(&vm->calls);
            push(vm, result);
            break;
        }
        case BOX: locals[arg] = object(zy_cell_new(heap, locals[arg])); break;
        case CELL_GET: push(vm, ((ZyCell *)data_of(locals[arg]))->value); break;
        case CELL_SET: ((ZyCell *)data_of(locals[arg]))->value = pop(vm); break;
        case OUTER_GET:
            assert(arg < closure->cell_count);
            push(vm, ((ZyCell *)zy_gc_data(closure->cells[arg]))->value);
            break;
        case CLOSURE: {
            const TestFunction *f = &functions[arg];
            push(vm, object(zy_closure_new(heap, &f->info, f->captures,
                                           f->capture_count, locals, closure)));
            break;
        }
        default: assert(0 && "unknown test opcode");
        }
    }

    if (status == ZY_CALL_OK) {
        assert(vm->top == 1);
        vm->top = 0;
        assert(zy_gc_collect(heap, NULL) && zy_heap_count(heap) == 0);
    }
    zy_heap_destroy(heap);
    return status;
}

static Vm vm;
static const ZyCapture slot0[] = {{.index = 0, .from_local = true}};
static const ZyCapture slot1[] = {{.index = 1, .from_local = true}};

/* double = make_multiplier(2); triple = make_multiplier(3)
 * show(double(5)); show(triple(5)) */
static void test_closures(void)
{
    const TestFunction program[] = {
        {{"main", 0, 2, NULL, 0}, NULL, 0,
         (const int[]){CLOSURE, 1, CONST, 2, CALL, 1, STORE, 0,
                       CLOSURE, 1, CONST, 3, CALL, 1, STORE, 1,
                       LOCAL, 0, CONST, 5, CALL, 1, SHOW,
                       LOCAL, 1, CONST, 5, CALL, 1, SHOW, CONST, 0, RETURN}},
        {{"make_multiplier", 1, 1, NULL, 0}, NULL, 0,
         (const int[]){BOX, 0, CLOSURE, 2, RETURN}},
        {{"multiply", 1, 1, NULL, 0}, slot0, 1,
         (const int[]){OUTER_GET, 0, LOCAL, 0, MUL, RETURN}},
    };
    assert(run(program, &vm) == ZY_CALL_OK);
    assert(vm.shown_count == 2 && vm.shown[0] == 10 && vm.shown[1] == 15);
}

/* x = 1; func get(): give x; x = 2; show(get()) inside a function */
static void test_assignment_is_seen(void)
{
    const TestFunction program[] = {
        {{"main", 0, 0, NULL, 0}, NULL, 0,
         (const int[]){CLOSURE, 1, CALL, 0, SHOW, CONST, 0, RETURN}},
        {{"outer", 0, 2, NULL, 0}, NULL, 0,
         (const int[]){BOX, 0, CONST, 1, CELL_SET, 0, CLOSURE, 2, STORE, 1,
                       CONST, 2, CELL_SET, 0, LOCAL, 1, CALL, 0, RETURN}},
        {{"get", 0, 0, NULL, 0}, slot0, 1, (const int[]){OUTER_GET, 0, RETURN}},
    };
    assert(run(program, &vm) == ZY_CALL_OK);
    assert(vm.shown_count == 1 && vm.shown[0] == 2);
}

/* func outer(n): func fact(k): ... k * fact(k - 1); give fact(n) */
static void test_nested_recursion(void)
{
    const TestFunction program[] = {
        {{"main", 0, 0, NULL, 0}, NULL, 0,
         (const int[]){CLOSURE, 1, CONST, 5, CALL, 1, SHOW, CONST, 0, RETURN}},
        {{"outer", 1, 2, NULL, 0}, NULL, 0,
         (const int[]){BOX, 1, CLOSURE, 2, CELL_SET, 1,
                       CELL_GET, 1, LOCAL, 0, CALL, 1, RETURN}},
        {{"fact", 1, 1, NULL, 0}, slot1, 1,
         (const int[]){LOCAL, 0, CONST, 1, SUB, JUMP_IF_POSITIVE, 10, CONST, 1, RETURN,
                       LOCAL, 0, OUTER_GET, 0, LOCAL, 0, CONST, 1, SUB, CALL, 1,
                       MUL, RETURN}},
    };
    assert(run(program, &vm) == ZY_CALL_OK);
    assert(vm.shown_count == 1 && vm.shown[0] == 120);
}

/* LANGUAGE_SPEC.md 8.3, with 1 for "Before" and 2 for "Hello". */
#define DECORATE                                                              \
    {{"decorate", 1, 2, NULL, 0}, NULL, 0,                                             \
     (const int[]){BOX, 0, CLOSURE, 2, STORE, 1, LOCAL, 1, RETURN}},          \
    {{"wrapped", 0, 0, NULL, 0}, slot0, 1,                                             \
     (const int[]){CONST, 1, SHOW, OUTER_GET, 0, CALL, 0, RETURN}},           \
    {{"greet", 0, 0, NULL, 0}, NULL, 0, (const int[]){CONST, 2, SHOW, CONST, 0, RETURN}}

static void test_decorator(void)
{
    const TestFunction program[] = {
        {{"main", 0, 1, NULL, 0}, NULL, 0,
         (const int[]){CLOSURE, 1, CLOSURE, 3, CALL, 1, STORE, 0,
                       LOCAL, 0, CALL, 0, RETURN}},
        DECORATE,
    };
    assert(run(program, &vm) == ZY_CALL_OK);
    assert(vm.shown_count == 2 && vm.shown[0] == 1 && vm.shown[1] == 2);
}

static void test_decorated_twice(void)
{
    const TestFunction program[] = {
        {{"main", 0, 0, NULL, 0}, NULL, 0,
         (const int[]){CLOSURE, 1, CLOSURE, 1, CLOSURE, 3, CALL, 1, CALL, 1,
                       CALL, 0, RETURN}},
        DECORATE,
    };
    assert(run(program, &vm) == ZY_CALL_OK);
    assert(vm.shown_count == 3);
    assert(vm.shown[0] == 1 && vm.shown[1] == 1 && vm.shown[2] == 2);
}

static void test_wrong_argument_count(void)
{
    const TestFunction program[] = {
        {{"main", 0, 0, NULL, 0}, NULL, 0,
         (const int[]){CLOSURE, 1, CLOSURE, 3, CALL, 1, CONST, 7, CALL, 1, RETURN}},
        DECORATE,
    };
    assert(run(program, &vm) == ZY_CALL_BAD_ARGC);
    assert(vm.shown_count == 0); /* wrapped never started */
}

int main(void)
{
    test_closures();
    test_assignment_is_seen();
    test_nested_recursion();
    test_decorator();
    test_decorated_twice();
    test_wrong_argument_count();
    puts("functions: 6 tests passed");
    return 0;
}
