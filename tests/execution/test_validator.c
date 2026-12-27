#include "zyron/bytecode.h"
#include "zyron/type.h"

#include <assert.h>
#include <math.h>
#include <string.h>

/* Use raw bytes so the emitter cannot mask malformed instructions. */
static void check(ZyBytecode *m, size_t index, bool valid, uint8_t *code, size_t size)
{
    ZyChunk *chunk = &m->chunks[index];
    chunk->code = code;
    chunk->size = chunk->capacity = size;
    ZyExecError error = {0};
    assert(zy_validate(m, &error) == valid);
    if (!valid) assert(strstr(error.message, "BytecodeError"));
}

#define CHECK(m, index, valid, ...) \
    check(m, index, valid, (uint8_t[]){__VA_ARGS__}, sizeof((uint8_t[]){__VA_ARGS__}))

int main(void)
{
    ZyChunk chunks[] = {{.fn = {.name = "<module>"}}, {.fn = {.name = "f"}}};
    ZyValue constant = zy_nil();
    ZyBytecode m = {.heap = zy_heap_create(zy_default_allocator()),
                    .chunks = chunks, .chunk_count = 1,
                    .constants = &constant, .constant_count = 1, .constant_capacity = 1};
    assert(m.heap);

    /* A balanced backedge and a conditional exit, then the same loop with
       a growing stack. Both layouts are structurally valid. */
    CHECK(&m, 0, true, ZY_BC_LOAD_SHOW, ZY_BC_JUMP_IF_FALSE, 11, 0, 0, 0,
          ZY_BC_JUMP, 0, 0, 0, 0, ZY_BC_HALT);
    assert(chunks[0].max_stack == 1);
    CHECK(&m, 0, false, ZY_BC_LOAD_SHOW, ZY_BC_JUMP_IF_FALSE, 12, 0, 0, 0,
          ZY_BC_LOAD_SHOW, ZY_BC_JUMP, 0, 0, 0, 0, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_LOAD_SHOW, ZY_BC_JUMP_IF_FALSE, 7, 0, 0, 0,
          ZY_BC_LOAD_SHOW, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_JUMP, 1, 0, 0, 0, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_JUMP, 5, 0, 0, 0);
    CHECK(&m, 0, false, ZY_BC_JUMP, 0, 0, 0);
    CHECK(&m, 0, false, ZY_BC_LOAD_SHOW, ZY_BC_ADD, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_LOAD_SHOW, ZY_BC_CALL, 1, 0, 0, 0, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_LOAD_SHOW, ZY_BC_HALT);
    CHECK(&m, 0, true, ZY_BC_BUILD_LIST, 0, 0, 0, 0, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_BUILD_LIST, 1, 0, 0, 0, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_BUILD_LIST, 255, 255, 255, 255, ZY_BC_HALT);
    CHECK(&m, 0, true, ZY_BC_BUILD_VECTOR, ZY_TYPE_TEXT, 0, 0, 0,
          ZY_BC_CHECK_VECTOR, ZY_TYPE_TEXT, 0, 0, 0, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, true, ZY_BC_LOAD_CONST, 0, 0, 0, 0, ZY_BC_BUILD_VECTOR,
          ZY_TYPE_NIL, 1, 0, 0, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_BUILD_VECTOR, ZY_TYPE_WHOLE, 1, 0, 0, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_BUILD_VECTOR, ZY_TYPE_WHOLE, 255, 255, 255);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_BUILD_VECTOR, ZY_TYPE_DYNAMIC, 0, 0, 0);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_BUILD_VECTOR, ZY_TYPE_TASK + 1, 0, 0, 0);
    CHECK(&m, 0, false, ZY_BC_CHECK_VECTOR, ZY_TYPE_WHOLE, 0, 0, 0, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_CHECK_VECTOR, ZY_TYPE_DYNAMIC, 0, 0, 0);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_CHECK_VECTOR, ZY_TYPE_TEXT, 1, 0, 0);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_CHECK_VECTOR, ZY_TYPE_WHOLE, 0, 0);
    CHECK(&m, 0, true, ZY_BC_LOAD_BUILTIN, ZY_BUILTIN_INPUT, 0, 0, 0,
          ZY_BC_CALL, 0, 0, 0, 0, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_LOAD_BUILTIN, ZY_BUILTIN_COUNT, 0, 0, 0);
    CHECK(&m, 0, true, ZY_BC_BUILD_SET, 0, 0, 0, 0, ZY_BC_BUILD_TUPLE, 1, 0, 0, 0,
          ZY_BC_LOAD_SHOW, ZY_BC_BUILD_MAP, 1, 0, 0, 0, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_LOAD_SHOW, ZY_BC_BUILD_MAP, 1, 0, 0, 0, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_BUILD_MAP, 0, 0, 0, 128);
    CHECK(&m, 0, false, ZY_BC_BUILD_SET, 1, 0, 0, 0, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_BUILD_TUPLE, 1, 0, 0, 0, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_BUILD_SET, 255, 255, 255, 255);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_BUILD_TUPLE, 255, 255, 255, 255);
    CHECK(&m, 0, true, ZY_BC_LOAD_SHOW, ZY_BC_DUP, ZY_BC_DUP2, ZY_BC_SLICE,
          ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_LOAD_SHOW, ZY_BC_DUP, ZY_BC_DUP, ZY_BC_SLICE, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_LOAD_SHOW, ZY_BC_GET_INDEX, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_LOAD_SHOW, ZY_BC_DUP, ZY_BC_SET_INDEX, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_LOAD_SHOW, ZY_BC_DUP2, ZY_BC_HALT);
    CHECK(&m, 0, true, ZY_BC_LOAD_SHOW, ZY_BC_DUP, ZY_BC_DUP2,
          ZY_BC_GET_INDEX, ZY_BC_SET_INDEX, ZY_BC_HALT);
    assert(chunks[0].max_stack == 4);
    CHECK(&m, 0, false, ZY_BC_LOAD_SHOW, ZY_BC_SPAN, 1, 0, 0, 0, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_NEXT, ZY_BC_HALT);
    /* DONE transfers no item. The fallthrough path has exactly one. */
    CHECK(&m, 0, true, ZY_BC_LOAD_SHOW, ZY_BC_NEXT_OR_JUMP, 7, 0, 0, 0,
          ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_LOAD_SHOW, ZY_BC_NEXT_OR_JUMP, 6, 0, 0, 0,
          ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_LOAD_SHOW, ZY_BC_NEXT_OR_JUMP, 3, 0, 0, 0,
          ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_STREAM, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_LOAD_SHOW, ZY_BC_EMIT, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_LOAD_SHOW, ZY_BC_RETURN);
    CHECK(&m, 0, false, ZY_BC_LOAD_SHOW, ZY_BC_POP);

    /* CHECK_TYPE validates the type id and preserves one value. The VM
       determines whether that value matches the annotation. */
    CHECK(&m, 0, true, ZY_BC_LOAD_SHOW, ZY_BC_CHECK_TYPE, ZY_TYPE_DYNAMIC, 0, 0, 0,
          ZY_BC_CHECK_TYPE, ZY_TYPE_TASK, 0, 0, 0, ZY_BC_POP, ZY_BC_HALT);
    assert(chunks[0].max_stack == 1);
    CHECK(&m, 0, false, ZY_BC_CHECK_TYPE, ZY_TYPE_WHOLE, 0, 0, 0, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_LOAD_SHOW, ZY_BC_CHECK_TYPE, ZY_TYPE_TASK + 1, 0, 0, 0,
          ZY_BC_POP, ZY_BC_HALT);

    /* A name plus four location fields, optional base/meta and name/value pairs. */
    CHECK(&m, 0, false, ZY_BC_LOAD_SHOW, ZY_BC_BUILD_CLASS, 0, 0, 0, 0, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, true, ZY_BC_LOAD_SHOW, ZY_BC_DUP, ZY_BC_DUP, ZY_BC_DUP, ZY_BC_DUP,
          ZY_BC_BUILD_CLASS, 0, 0, 0, 0, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, true, ZY_BC_LOAD_SHOW, ZY_BC_DUP, ZY_BC_DUP, ZY_BC_DUP, ZY_BC_DUP,
          ZY_BC_DUP, ZY_BC_DUP, ZY_BC_DUP, ZY_BC_DUP,
          ZY_BC_BUILD_CLASS, 7, 0, 0, 0, ZY_BC_POP, ZY_BC_HALT);
    assert(chunks[0].max_stack == 9);
    CHECK(&m, 0, false, ZY_BC_LOAD_SHOW, ZY_BC_DUP, ZY_BC_DUP, ZY_BC_DUP,
          ZY_BC_DUP, ZY_BC_DUP, ZY_BC_DUP, ZY_BC_DUP,
          ZY_BC_BUILD_CLASS, 7, 0, 0, 0, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_BUILD_CLASS, 255, 255, 255, 255, ZY_BC_HALT);

    /* Rescues have their own entry depth, even for an unreachable ATTEMPT. */
    CHECK(&m, 0, true, ZY_BC_ATTEMPT, 7, 0, 0, 0, ZY_BC_LOAD_SHOW, ZY_BC_TRIGGER,
          ZY_BC_POP, ZY_BC_HALT);
    assert(chunks[0].rescue_count == 1);
    CHECK(&m, 0, true, ZY_BC_ATTEMPT, 19, 0, 0, 0, ZY_BC_ATTEMPT, 17, 0, 0, 0,
          ZY_BC_LOAD_SHOW, ZY_BC_JUMP_IF_FALSE, 16, 0, 0, 0, ZY_BC_HALT,
          ZY_BC_POP, ZY_BC_HALT, ZY_BC_POP, ZY_BC_HALT);
    assert(chunks[0].rescue_count == 2);
    CHECK(&m, 0, true, ZY_BC_HALT, ZY_BC_ATTEMPT, 7, 0, 0, 0, ZY_BC_HALT,
          ZY_BC_POP, ZY_BC_HALT);
    assert(chunks[0].rescue_count == 1 && chunks[0].max_stack == 1);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_ATTEMPT, 7, 0, 0, 0, ZY_BC_HALT,
          ZY_BC_POP, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_LOAD_SHOW, ZY_BC_ATTEMPT, 8, 0, 0, 0, ZY_BC_POP,
          ZY_BC_HALT, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_ATTEMPT, 10, 0, 0, 0, ZY_BC_JUMP, 10, 0, 0, 0,
          ZY_BC_JUMP, 10, 0, 0, 0); /* normal and rescue entries disagree */
    CHECK(&m, 0, false, ZY_BC_ATTEMPT, 6, 0, 0, 0, ZY_BC_HALT); /* past end */
    CHECK(&m, 0, false, ZY_BC_ATTEMPT, 6, 0, 0, 0, ZY_BC_JUMP, 10, 0, 0, 0, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_ATTEMPT, 6, 0, 0, 0, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_POP, ZY_BC_HALT, ZY_BC_ATTEMPT, 1, 0, 0, 0,
          ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_TRIGGER);
    CHECK(&m, 0, false, ZY_BC_ASYNC, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_AWAIT, ZY_BC_HALT);
    CHECK(&m, 0, true, ZY_BC_LOAD_SHOW, ZY_BC_AWAIT, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_CANCEL, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_SOURCE, 5, 0, 0, 0, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_SOURCE, 7, 0, 0, 0, ZY_BC_AWAIT, ZY_BC_HALT);
    CHECK(&m, 0, true, ZY_BC_LOAD_SHOW, ZY_BC_TRIGGER);
    assert(chunks[0].rescue_count == 0);

    /* An early exit must not hide malformed instructions. */
    CHECK(&m, 0, false, ZY_BC_HALT, 0xff);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_CHECK_TYPE, ZY_TYPE_REAL, 0, 0);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_LOAD_SHOW, ZY_BC_CHECK_TYPE, ZY_TYPE_DYNAMIC, 0, 0, 128,
          ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_JUMP, 3, 0, 0, 0);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_LOAD_CONST, 1, 0, 0, 0, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_LOAD_FUNC, 0, 0, 0, 0, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_CALL, 255, 255, 255, 255, ZY_BC_HALT);

    CHECK(&m, 0, false, ZY_BC_IMPORT, 0, 0, 0, 0, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_GET_ATTR, 0, 0, 0, 0, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_SET_ATTR, 1, 0, 0, 0, ZY_BC_HALT);
    assert(zy_text_new(m.heap, "_lib2", 5, &constant) == ZY_VAL_OK);
    CHECK(&m, 0, true, ZY_BC_LOAD_SHOW, ZY_BC_DUP, ZY_BC_GET_ATTR, 0, 0, 0, 0,
          ZY_BC_SET_ATTR, 0, 0, 0, 0, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_LOAD_SHOW, ZY_BC_SET_ATTR, 0, 0, 0, 0, ZY_BC_HALT);
    CHECK(&m, 0, true, ZY_BC_IMPORT, 0, 0, 0, 0, ZY_BC_POP, ZY_BC_HALT);
    const char *invalid[] = {"", "../foo", "a.b", "2lib", "a/b", "a\\b"};
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        assert(zy_text_new(m.heap, invalid[i], strlen(invalid[i]), &constant) == ZY_VAL_OK);
        assert(!zy_validate(&m, NULL));
    }
    assert(zy_text_new(m.heap, "lib\0x", 5, &constant) == ZY_VAL_OK);
    assert(!zy_validate(&m, NULL));
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_GET_ATTR, 0, 0, 0, 0, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_SET_ATTR, 0, 0, 0, 0, ZY_BC_HALT);
    constant = zy_real(INFINITY);
    CHECK(&m, 0, false, ZY_BC_HALT);
    constant = zy_whole(1);

    chunks[0].fn.local_count = ZY_EXEC_MAX_SLOTS - 1;
    CHECK(&m, 0, false, ZY_BC_LOAD_SHOW, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_BUILD_CLASS, 0, 0, 0, 0, ZY_BC_HALT);
    CHECK(&m, 0, false, ZY_BC_ATTEMPT, 6, 0, 0, 0, ZY_BC_HALT, ZY_BC_POP, ZY_BC_HALT);
    CHECK(&m, 0, true, ZY_BC_HALT);
    chunks[0].fn.local_count = 1;
    m.chunk_count = 2;
    chunks[1].fn.arity = chunks[1].fn.local_count = 2;
    CHECK(&m, 1, true, ZY_BC_LOAD, 1, 0, 0, 0, ZY_BC_LOAD_GLOBAL, 0, 0, 0, 0,
          ZY_BC_ADD, ZY_BC_RETURN);
    assert(chunks[1].max_stack == 2);
    CHECK(&m, 1, false, ZY_BC_LOAD_GLOBAL, 1, 0, 0, 0, ZY_BC_RETURN);
    CHECK(&m, 1, false, ZY_BC_LOAD, 2, 0, 0, 0, ZY_BC_RETURN);
    CHECK(&m, 1, false, ZY_BC_HALT);
    CHECK(&m, 1, false, ZY_BC_RETURN);
    CHECK(&m, 1, false, ZY_BC_LOAD_SHOW, ZY_BC_LOAD_SHOW, ZY_BC_RETURN);
    CHECK(&m, 1, false, ZY_BC_LOAD_CAPTURE, 0, 0, 0, 0, ZY_BC_RETURN);
    CHECK(&m, 1, false, ZY_BC_LOAD_SHOW, ZY_BC_AWAIT, ZY_BC_RETURN);
    CHECK(&m, 1, true, ZY_BC_ASYNC, ZY_BC_LOAD_SHOW, ZY_BC_AWAIT, ZY_BC_RETURN);
    CHECK(&m, 1, false, ZY_BC_ASYNC, ZY_BC_JUMP, 0, 0, 0, 0);
    CHECK(&m, 1, false, ZY_BC_ASYNC, ZY_BC_ASYNC, ZY_BC_LOAD_SHOW, ZY_BC_RETURN);
    CHECK(&m, 1, true, ZY_BC_STREAM, ZY_BC_LOAD_SHOW, ZY_BC_EMIT, ZY_BC_LOAD_SHOW, ZY_BC_RETURN);
    assert(chunks[1].is_stream && !chunks[1].is_async && chunks[1].entry == 1);
    CHECK(&m, 1, false, ZY_BC_STREAM, ZY_BC_EMIT, ZY_BC_LOAD_SHOW, ZY_BC_RETURN);
    CHECK(&m, 1, false, ZY_BC_STREAM, ZY_BC_LOAD_SHOW, ZY_BC_DUP, ZY_BC_EMIT, ZY_BC_RETURN);
    CHECK(&m, 1, false, ZY_BC_LOAD_SHOW, ZY_BC_EMIT, ZY_BC_LOAD_SHOW, ZY_BC_RETURN);
    CHECK(&m, 1, false, ZY_BC_STREAM, ZY_BC_LOAD_SHOW, ZY_BC_AWAIT, ZY_BC_RETURN);
    CHECK(&m, 1, false, ZY_BC_ASYNC, ZY_BC_STREAM, ZY_BC_LOAD_SHOW, ZY_BC_RETURN);
    CHECK(&m, 1, false, ZY_BC_STREAM, ZY_BC_ASYNC, ZY_BC_LOAD_SHOW, ZY_BC_RETURN);
    CHECK(&m, 1, false, ZY_BC_STREAM, ZY_BC_JUMP, 0, 0, 0, 0);
    CHECK(&m, 1, false, ZY_BC_CAPTURE_LOCAL, 0, 0, 0, 0);
    CHECK(&m, 1, false, ZY_BC_CAPTURE_LOCAL, 0, 0, 0, 0, ZY_BC_JUMP, 0, 0, 0, 0);
    CHECK(&m, 1, false, ZY_BC_LOAD_SHOW, ZY_BC_CAPTURE_LOCAL, 0, 0, 0, 0, ZY_BC_RETURN);
    CHECK(&m, 1, true, ZY_BC_CAPTURE_LOCAL, 0, 0, 0, 0,
          ZY_BC_LOAD_CAPTURE, 0, 0, 0, 0, ZY_BC_RETURN);
    /* A capture that has no parent local or enclosing cell is rejected
     * even if the instruction that creates it is unreachable. */
    CHECK(&m, 0, false, ZY_BC_HALT, ZY_BC_LOAD_FUNC, 1, 0, 0, 0, ZY_BC_HALT);
    CHECK(&m, 0, true, ZY_BC_HALT);
    CHECK(&m, 1, false, ZY_BC_CAPTURE_LOCAL, 2, 0, 0, 0,
          ZY_BC_LOAD_FUNC, 1, 0, 0, 0, ZY_BC_RETURN);
    CHECK(&m, 1, false, ZY_BC_CAPTURE_OUTER, 1, 0, 0, 0,
          ZY_BC_LOAD_FUNC, 1, 0, 0, 0, ZY_BC_RETURN);
    zy_heap_destroy(m.heap);
    return 0;
}
