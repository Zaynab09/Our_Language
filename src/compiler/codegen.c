#include "zyron/bytecode.h"
#include "zyron/collection.h"
#include "zyron/semantic.h"
#include "collections/table.h"
#include "lexer/literal.h"
#include "source_position.h"

#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    size_t start;
    uint32_t exits;
} Loop;

typedef enum { FALLTHROUGH, RAISE, GIVE, STOP, SKIP, EXIT_COUNT } ExitKind;

typedef struct {
    Loop *loop;
    uint32_t exits[EXIT_COUNT];
} Cleanup;

typedef struct {
    ZySemantic *semantic;
    ZySource source;
    ZyBytecode *module;
    ZyMap *indices;
    ZyExecError *error;
    const ZySemanticFunction *function;
    ZyBindingType binding_type;
    const void *type_context;
    ZyChunk *chunk;
    Loop *loop;
    Cleanup *cleanup;
    ZyExecPosition position;
} Compiler;

static bool generate(Compiler *c, const ZyAstNode *node);

static bool matches(const Compiler *c, ZySourceSpan span, const char *word)
{
    size_t length = span.end - span.begin;
    return strlen(word) == length &&
           !memcmp(c->semantic->source + span.begin, word, length);
}

static bool emit(Compiler *c, ZyOpcode op, size_t argument)
{
    return (argument <= UINT32_MAX && zy_emit(c->chunk, op, (uint32_t)argument)) ||
           zy_exec_error(c->error, 0, "CompileError: bytecode too large or out of memory");
}

/* Language equality would silently turn a real 1.0 into a whole 1.
 * Only merge identical scalars and byte-for-byte equal UTF-8 strings. */
static ZyCollStatus same_constant(const void *a, const void *b, void *context, bool *out)
{
    ZyValue x = *(const ZyValue *)a, y = *(const ZyValue *)b;
    if (x.tag == ZY_VALUE_OBJECT && y.tag == ZY_VALUE_OBJECT) {
        return zy_value_item_equal(a, b, context, out);
    }
    *out = zy_value_identical(x, y);
    return ZY_COLL_OK;
}

static bool constant(Compiler *c, ZyOpcode op, ZyValue value)
{
    const void *found;
    ZyCollStatus status = zy_map_get(c->indices, &value, &found);
    if (status == ZY_COLL_OK) return emit(c, op, *(const uint32_t *)found);
    ZyBytecode *module = c->module;
    if (module->constant_count >= ZY_EXEC_MAX_CONSTANTS) {
        return zy_exec_error(c->error, 0, "CompileError: too many constants");
    }
    if (module->constant_count == module->constant_capacity) {
        size_t cap = module->constant_capacity ? 2 * module->constant_capacity : 16;
        ZyValue *pool = realloc(module->constants, cap * sizeof *pool);
        if (!pool) return zy_exec_error(c->error, 0, "MemoryError: constant pool");
        module->constants = pool;
        module->constant_capacity = cap;
    }
    uint32_t index = (uint32_t)module->constant_count;
    if (status != ZY_COLL_NO_KEY || zy_map_set(c->indices, &value, &index) != ZY_COLL_OK) {
        return zy_exec_error(c->error, 0, "MemoryError: constant index");
    }
    module->constants[module->constant_count++] = value;
    return emit(c, op, index);
}

static bool make_text(Compiler *c, size_t offset, const char *bytes, size_t n, ZyValue *out)
{
    ZyValueStatus status = zy_text_new(c->module->heap, bytes, n, out);
    if (status != ZY_VAL_OK) {
        return zy_exec_error(c->error, offset, status == ZY_VAL_OOM
                             ? "MemoryError: text" : "CompileError: invalid UTF-8");
    }
    return true;
}

/* The semantic scratch buffer holds a full source length. A decoded
 * literal is never longer than its spelling and may contain zero bytes. */
static bool quoted_value(Compiler *c, ZySourceSpan span, ZyValue *out)
{
    ZySourceSpan bad = {0};
    ZyLiteralStatus status;
    if (c->source.bytes[span.begin] == '"') {
        size_t length;
        char *buffer = c->semantic->name;
        status = zy_literal_text(c->source, span, buffer, &length, &bad);
        if (status == ZY_LITERAL_OK) return make_text(c, span.begin, buffer, length, out);
    } else {
        uint32_t code;
        status = zy_literal_rune(c->source, span, &code, &bad);
        if (status == ZY_LITERAL_OK) {
            *out = zy_rune(code);
            return true;
        }
    }
    if (status == ZY_LITERAL_BAD_ESCAPE) {
        /* Point at the offending character as in existing CLI diagnostics. */
        if (bad.end - bad.begin == 1)
            return zy_exec_error(c->error, bad.begin, "CompileError: incomplete escape");
        return zy_exec_error(c->error, bad.begin + 1, "CompileError: unknown escape");
    }
    if (status == ZY_LITERAL_BAD_UTF8)
        return zy_exec_error(c->error, bad.begin, "CompileError: invalid UTF-8 in literal");
    if (status == ZY_LITERAL_BAD_RUNE)
        return zy_exec_error(c->error, bad.begin, "CompileError: invalid rune literal");
    return zy_exec_error(c->error, span.begin, "CompileError: invalid quoted literal");
}

static bool read_literal(Compiler *c, ZySourceSpan span, ZyValue *out)
{
    if (matches(c, span, "nil")) {
        *out = zy_nil();
        return true;
    }
    if (matches(c, span, "true") || matches(c, span, "false")) {
        *out = zy_logic(matches(c, span, "true"));
        return true;
    }
    size_t n = span.end - span.begin;
    const char *source = c->semantic->source + span.begin;
    if (n && (*source == '"' || *source == '\'')) return quoted_value(c, span, out);
    /* Numeric tokens need a terminator. Source slices need not have one. */
    char *token = c->semantic->name;
    memcpy(token, source, n);
    token[n] = '\0';
    char *end;
    errno = 0;
    if (strpbrk(token, ".eE")) {
        double number = strtod(token, &end);
        if (end == token + n && isfinite(number) && !(errno == ERANGE && number == 0)) {
            *out = zy_real(number);
            return true;
        }
    } else {
        intmax_t number = strtoimax(token, &end, 10);
        if (n && end == token + n && !errno && number >= INT64_MIN && number <= INT64_MAX) {
            *out = zy_whole((int64_t)number);
            return true;
        }
    }
    return zy_exec_error(c->error, span.begin, "CompileError: number out of range");
}

static bool load_name(Compiler *c, ZySourceSpan span)
{
    ZyNameRef ref = zy_semantic_resolve(c->semantic, c->function->scope, span);
    switch (ref.kind) {
    case ZY_NAME_GLOBAL:
        return emit(c, c->chunk == c->module->chunks ? ZY_BC_LOAD : ZY_BC_LOAD_GLOBAL,
                    (size_t)ref.index);
    case ZY_NAME_LOCAL:
        return emit(c, ZY_BC_LOAD, (size_t)ref.index);
    case ZY_NAME_BUILTIN:
        return ref.index == ZY_BUILTIN_SHOW ? emit(c, ZY_BC_LOAD_SHOW, 0)
                                            : emit(c, ZY_BC_LOAD_BUILTIN, (size_t)ref.index);
    case ZY_NAME_CAPTURE:
        return emit(c, ZY_BC_LOAD_CAPTURE, (size_t)ref.index);
    case ZY_NAME_NO_MEMORY:
        return zy_exec_error(c->error, span.begin, "MemoryError: resolving name");
    default:
        return zy_exec_error(c->error, span.begin, "NameError: unknown name");
    }
}

static bool slot_type(Compiler *c, size_t slot, ZyType *type)
{
    const ZySymbol *symbol = &c->function->scope->symbols[slot];
    /* A source annotation applies to the whole scope, even to earlier
     * stores. The embedding API may supply types for unannotated names. */
    *type = symbol->type;
    if (!symbol->annotated && c->binding_type)
        *type = c->binding_type(c->type_context, c->function->node, symbol->name);
    return (unsigned)*type <= ZY_TYPE_TASK ||
           zy_exec_error(c->error, zy_ast_view(c->function->node)->span.begin,
                         "CompileError: invalid type for %.80s", symbol->name);
}

/* The positive magnitude of INT64_MIN does not fit in a whole. */
static bool is_min_whole(Compiler *c, const ZyAstSpec *unary)
{
    const ZyAstSpec *operand = zy_ast_view(unary->as.unary.operand);
    if (operand->kind != ZY_AST_LITERAL || !matches(c, unary->as.unary.op, "-")) return false;
    ZySourceSpan digits = operand->span;
    while (digits.begin < digits.end && c->semantic->source[digits.begin] == '0') {
        digits.begin++;
    }
    return matches(c, digits, "9223372036854775808");
}

static bool assigned_value(Compiler *c, ZyType type, const ZyAstNode *rhs)
{
    if (type == ZY_TYPE_DYNAMIC) return generate(c, rhs);
    const ZyAstSpec *value = zy_ast_view(rhs);
    ZyValue raw = zy_nil(), converted;
    if (value->kind == ZY_AST_LITERAL) {
        if (!read_literal(c, value->span, &raw)) return false;
    } else if (value->kind == ZY_AST_UNARY && is_min_whole(c, value)) {
        raw = zy_whole(INT64_MIN);
    } else if (value->kind == ZY_AST_UNARY &&
               zy_ast_view(value->as.unary.operand)->kind == ZY_AST_LITERAL &&
               (matches(c, value->as.unary.op, "-") || matches(c, value->as.unary.op, "+"))) {
        ZyValue operand = zy_nil();
        if (!read_literal(c, zy_ast_view(value->as.unary.operand)->span, &operand)) return false;
        ZyUnary sign = matches(c, value->as.unary.op, "-") ? ZY_UNARY_MINUS : ZY_UNARY_PLUS;
        ZyValueStatus status = zy_value_unary(sign, operand, &raw);
        if (status != ZY_VAL_OK) {
            return zy_exec_error(c->error, value->span.begin, "%s", zy_exec_value_message(status));
        }
    } else {
        return generate(c, rhs);
    }
    ZyValueStatus status = zy_type_coerce_literal(type, raw, &converted);
    if (status != ZY_VAL_OK) {
        return zy_exec_error(c->error, value->span.begin, "%s", zy_exec_value_message(status));
    }
    return constant(c, ZY_BC_LOAD_CONST, converted);
}

/* A vector literal has an element type even when it is empty. Converting
 * known literals here keeps octet range checks identical to scalar slots.
 * BUILD_VECTOR checks computed elements before publishing the container. */
static bool binding_value(Compiler *c, ZyType type, ZyType item, const ZyAstNode *rhs)
{
    if (item != ZY_TYPE_DYNAMIC && rhs && zy_ast_view(rhs)->kind == ZY_AST_LIST) {
        ZyAstList values = zy_ast_view(rhs)->as.children;
        if (values.count >= ZY_EXEC_MAX_SLOTS)
            return zy_exec_error(c->error, zy_ast_view(rhs)->span.begin, "CompileError: vector too large");
        for (size_t i = 0; i < values.count; i++)
            if (!assigned_value(c, item, values.items[i])) return false;
        return emit(c, ZY_BC_BUILD_VECTOR, (values.count << ZY_VECTOR_SHIFT) | (size_t)item);
    }
    if (rhs && !assigned_value(c, type, rhs)) return false;
    if (item != ZY_TYPE_DYNAMIC) return emit(c, ZY_BC_CHECK_VECTOR, (size_t)item);
    return type == ZY_TYPE_DYNAMIC || emit(c, ZY_BC_CHECK_TYPE, (size_t)type);
}

static bool store_slot(Compiler *c, size_t slot, ZyType type, const ZyAstNode *rhs)
{
    return binding_value(c, type, c->function->scope->symbols[slot].element_type, rhs) &&
           emit(c, ZY_BC_STORE, slot);
}

/* Function declarations and imports have already pushed their value.
 * For assignments, convert a literal before interning it. In particular,
 * whole -> octet is only legal for a literal, never for a computed value. */
static bool store_name(Compiler *c, ZySourceSpan span, const ZyAstNode *rhs)
{
    ZyNameRef ref = zy_semantic_resolve(c->semantic, c->function->scope, span);
    if (ref.kind != ZY_NAME_LOCAL && !(ref.kind == ZY_NAME_GLOBAL && c->chunk == c->module->chunks)) {
        return zy_exec_error(c->error, span.begin, "CompileError: invalid assignment target");
    }
    size_t slot = (size_t)ref.index;
    ZyType type;
    if (!slot_type(c, slot, &type)) return false;
    return store_slot(c, slot, type, rhs);
}

static bool operation(Compiler *c, ZySourceSpan span, unsigned operands)
{
    for (unsigned i = 0; i < 256; i++) {
        const ZyOpcodeInfo *info = &zy_opcodes[i];
        if (info->spelling && info->pops == operands && matches(c, span, info->spelling)) {
            return emit(c, (ZyOpcode)i, 0);
        }
    }
    return zy_exec_error(c->error, span.begin, "CompileError: unsupported operator");
}

/* Unresolved jumps to the same target form a chain in their own operands.
 * Patching uses offsets because emitting a branch body may move code. */
static bool jump(Compiler *c, ZyOpcode op, uint32_t *head)
{
    uint32_t at = (uint32_t)c->chunk->size;
    if (!emit(c, op, *head)) return false;
    *head = at;
    return true;
}

static void patch(Compiler *c, uint32_t head)
{
    while (head != UINT32_MAX) {
        uint8_t *operand = c->chunk->code + head + 1;
        head = zy_read_u32(operand);
        zy_write_u32(operand, (uint32_t)c->chunk->size);
    }
}

static bool binary(Compiler *c, const ZyAstSpec *spec)
{
    ZySourceSpan op = spec->as.binary.op;
    if (!generate(c, spec->as.binary.left)) return false;
    bool negate = spec->as.binary.code == ZY_AST_OP_NOT_WITHIN;
    if (negate || matches(c, op, "within"))
        return generate(c, spec->as.binary.right) && emit(c, ZY_BC_WITHIN, 0) &&
               (!negate || emit(c, ZY_BC_NOT, 0));
    bool either = matches(c, op, "or");
    bool fallback = matches(c, op, "??");
    if (!either && !fallback && !matches(c, op, "and")) {
        return generate(c, spec->as.binary.right) && operation(c, op, 2);
    }

    /* Test a copy. Keep the first operand if the right side is skipped. */
    uint32_t done = UINT32_MAX;
    if (!emit(c, ZY_BC_DUP, 0) || (either && !emit(c, ZY_BC_NOT, 0)) ||
        (fallback && !emit(c, ZY_BC_IS_NIL, 0)) ||
        !jump(c, ZY_BC_JUMP_IF_FALSE, &done) || !emit(c, ZY_BC_POP, 0) ||
        !generate(c, spec->as.binary.right)) return false;
    patch(c, done);
    return true;
}

static bool conditional(Compiler *c, const ZyAstSpec *spec)
{
    uint32_t done = UINT32_MAX;
    ZyAstList alternatives = spec->as.when.maybe;
    for (size_t i = 0; i <= alternatives.count; i++) {
        const ZyAstSpec *arm = i ? zy_ast_view(alternatives.items[i - 1]) : spec;
        uint32_t next = UINT32_MAX;
        if (!generate(c, arm->as.when.condition) || !jump(c, ZY_BC_JUMP_IF_FALSE, &next) ||
            !generate(c, arm->as.when.body)) return false;
        if ((i < alternatives.count || spec->as.when.else_body) &&
            !jump(c, ZY_BC_JUMP, &done)) return false;
        patch(c, next);
    }
    if (spec->as.when.else_body && !generate(c, spec->as.when.else_body)) return false;
    patch(c, done);
    return true;
}

static bool until(Compiler *c, const ZyAstSpec *spec)
{
    Loop loop = {.start = c->chunk->size, .exits = UINT32_MAX};
    Loop *outer = c->loop;
    c->loop = &loop;
    bool ok = generate(c, spec->as.until.condition) && emit(c, ZY_BC_NOT, 0) &&
              jump(c, ZY_BC_JUMP_IF_FALSE, &loop.exits) && generate(c, spec->as.until.body) &&
              emit(c, ZY_BC_JUMP, loop.start);
    c->loop = outer;
    if (ok) patch(c, loop.exits);
    return ok;
}

static bool name_operand(Compiler *c, ZyOpcode op, ZySourceSpan span)
{
    ZyValue name = zy_nil();
    return make_text(c, span.begin, c->semantic->source + span.begin,
                     span.end - span.begin, &name) && constant(c, op, name);
}

/* A hidden local keeps the cursor live across emit, await and exception
 * handlers. The body, including any ATTEMPT, starts with no temporaries. */
static bool cycle(Compiler *c, const ZyAstSpec *spec)
{
    size_t cursor = c->chunk->fn.local_count++;
    if (!generate(c, spec->as.cycle.source) || !emit(c, ZY_BC_ITER, 0) ||
        !emit(c, ZY_BC_STORE, cursor)) return false;
    Loop loop = {.start = c->chunk->size, .exits = UINT32_MAX};
    Loop *outer = c->loop;
    c->loop = &loop;
    bool ok = emit(c, ZY_BC_LOAD, cursor) && jump(c, ZY_BC_NEXT_OR_JUMP, &loop.exits) &&
              store_name(c, spec->as.cycle.name, NULL) && generate(c, spec->as.cycle.body) &&
              emit(c, ZY_BC_JUMP, loop.start);
    c->loop = outer;
    if (!ok) return false;
    patch(c, loop.exits);
    return constant(c, ZY_BC_LOAD_CONST, zy_nil()) && emit(c, ZY_BC_STORE, cursor);
}

static bool assignment(Compiler *c, const ZyAstSpec *spec)
{
    const ZyAstSpec *target = zy_ast_view(spec->as.assign.target);
    if (target->kind == ZY_AST_NAME)
        return store_name(c, target->span, spec->as.assign.value);

    /* Save the receiver (and index) below the old value. Even a call or
     * await on the RHS cannot cause the target expression to run twice. */
    bool index = target->kind == ZY_AST_INDEX;
    if (index) {
        if (!generate(c, target->as.index.object) || !generate(c, target->as.index.index))
            return false;
    } else if (target->kind == ZY_AST_MEMBER) {
        if (!generate(c, target->as.member.object)) return false;
    } else return zy_exec_error(c->error, target->span.begin, "CompileError: invalid target");

    ZySourceSpan op = spec->as.assign.compound_op;
    if (op.end) {
        if (index) {
            if (!emit(c, ZY_BC_DUP2, 0) || !emit(c, ZY_BC_GET_INDEX, 0)) return false;
        } else if (!emit(c, ZY_BC_DUP, 0) ||
                   !name_operand(c, ZY_BC_GET_ATTR, target->as.member.name)) return false;
    }
    ZyType item = index && !op.end
        ? zy_semantic_element_type(c->semantic, c->function->scope, target->as.index.object)
        : ZY_TYPE_DYNAMIC;
    if (!assigned_value(c, item, spec->as.assign.value)) return false;
    if (op.end) {
        op.end--; /* the final '=' belongs to the assignment */
        if (!operation(c, op, 2)) return false;
    }
    return index ? emit(c, ZY_BC_SET_INDEX, 0)
                 : name_operand(c, ZY_BC_SET_ATTR, target->as.member.name);
}

static bool expressions(Compiler *c, ZyAstList list)
{
    for (size_t i = 0; i < list.count; i++)
        if (!generate(c, list.items[i])) return false;
    return true;
}

static bool call_expression(Compiler *c, const ZyAstSpec *spec)
{
    const ZyAstSpec *fn = zy_ast_view(spec->as.call.callee);
    ZyAstList args = spec->as.call.args;
    if (fn->kind == ZY_AST_NAME) {
        ZyNameRef ref = zy_semantic_resolve(c->semantic, c->function->scope, fn->span);
        if (ref.kind == ZY_NAME_BUILTIN) {
            const ZyBuiltinInfo *info = &zy_builtins[ref.index];
            if (args.count < info->minimum || args.count > info->maximum) {
                if (info->minimum == info->maximum)
                    return zy_exec_error(c->error, fn->span.begin, "CompileError: %s expects 1 argument",
                                         info->fn.name);
                return zy_exec_error(c->error, fn->span.begin,
                                     "CompileError: %s expects %zu or %zu arguments",
                                     info->fn.name, info->minimum, info->maximum);
            }
            /* Keep the existing compact instructions for direct calls. */
            switch (ref.index) {
            case ZY_BUILTIN_SPAN: return expressions(c, args) && emit(c, ZY_BC_SPAN, args.count);
            case ZY_BUILTIN_CANCEL: return expressions(c, args) && emit(c, ZY_BC_CANCEL, 0);
            case ZY_BUILTIN_ITER: return expressions(c, args) && emit(c, ZY_BC_ITER, 0);
            case ZY_BUILTIN_NEXT: return expressions(c, args) && emit(c, ZY_BC_NEXT, 0);
            default: break;
            }
        }
    }
    return generate(c, spec->as.call.callee) && expressions(c, args) &&
           emit(c, ZY_BC_CALL, args.count);
}

static bool load_function(Compiler *c, const ZyAstNode *node)
{
    const ZySemanticFunction *fn = zy_semantic_function(c->semantic, node);
    if (!fn) return zy_exec_error(c->error, zy_ast_view(node)->span.begin,
                                  "CompileError: missing function scope");
    return emit(c, ZY_BC_LOAD_FUNC, (size_t)(fn - c->semantic->functions));
}

static bool source_location(Compiler *c, ZySourceSpan name)
{
    zy_exec_locate(&c->position, c->semantic->source, name.begin);
    return constant(c, ZY_BC_LOAD_CONST, zy_whole(name.file_id)) &&
           constant(c, ZY_BC_LOAD_CONST, zy_whole((int64_t)name.begin)) &&
           constant(c, ZY_BC_LOAD_CONST, zy_whole((int64_t)c->position.line)) &&
           constant(c, ZY_BC_LOAD_CONST, zy_whole((int64_t)c->position.column));
}

static bool blueprint(Compiler *c, const ZyAstSpec *spec)
{
    ZyAstList bases = spec->as.blueprint.bases;
    const ZyAstNode *meta = spec->as.blueprint.meta;
    if (bases.count > 1)
        return zy_exec_error(c->error, spec->span.begin,
                             "CompileError: v0.1 supports only one base class");
    if (!name_operand(c, ZY_BC_LOAD_CONST, spec->as.blueprint.name)) return false;
    if (bases.count && !generate(c, bases.items[0])) return false;
    if (meta && !generate(c, meta)) return false;

    /* Both fields and methods belong to the factory namespace. Evaluate
     * initializers in the enclosing scope, in declaration order. */
    ZyAstList body = zy_ast_view(spec->as.blueprint.body)->as.children;
    size_t count = 0;
    for (size_t i = 0; i < body.count; i++) {
        const ZyAstSpec *member = zy_ast_view(body.items[i]);
        if (member->kind == ZY_AST_NULL) continue;
        if (member->kind == ZY_AST_FUNC) {
            if (!name_operand(c, ZY_BC_LOAD_CONST, member->as.func.name) ||
                !load_function(c, body.items[i])) return false;
        } else if (member->kind == ZY_AST_ASSIGN) {
            const ZyAstSpec *field = zy_ast_view(member->as.assign.target);
            /* A field belongs to the class namespace, not the enclosing
             * function's symbol table. Check it before invoking the factory. */
            ZySourceSpan annotation = member->as.assign.type_name;
            ZyType type, item;
            if (zy_semantic_annotation(c->semantic, annotation, member->as.assign.element_type,
                                       &type, &item) != ZY_SEMANTIC_OK)
                return zy_exec_error(c->error, annotation.begin, "TypeError: unknown field type");
            if (!name_operand(c, ZY_BC_LOAD_CONST, field->span) ||
                !binding_value(c, type, item, member->as.assign.value))
                return false;
        } else {
            return zy_exec_error(c->error, member->span.begin,
                                 "CompileError: expected a field or method");
        }
        count++;
    }
    size_t arg = (count << ZY_CLASS_SHIFT) | (bases.count ? ZY_CLASS_BASE : 0u) |
                 (meta ? ZY_CLASS_META : 0u);
    return source_location(c, spec->as.blueprint.name) &&
           emit(c, ZY_BC_BUILD_CLASS, arg) && store_name(c, spec->as.blueprint.name, NULL);
}

static bool leave(Compiler *c, ExitKind kind)
{
    /* A loop inside the protected body can stop or skip without leaving
     * that body. A loop enclosing it must wait for cleanup first. */
    if (c->cleanup && (kind == GIVE || c->cleanup->loop == c->loop))
        return jump(c, ZY_BC_JUMP, &c->cleanup->exits[kind]);
    if (kind == GIVE) return emit(c, ZY_BC_RETURN, 0);
    if (kind == STOP) return jump(c, ZY_BC_JUMP, &c->loop->exits);
    return emit(c, ZY_BC_JUMP, c->loop->start);
}

static bool protected_body(Compiler *c, const ZyAstSpec *spec)
{
    if (!spec->as.attempt.rescue) return generate(c, spec->as.attempt.body);
    uint32_t rescue = UINT32_MAX, done = UINT32_MAX;
    if (!jump(c, ZY_BC_ATTEMPT, &rescue) || !generate(c, spec->as.attempt.body) ||
        !jump(c, ZY_BC_JUMP, &done)) return false;
    patch(c, rescue);
    /* The handler receives the original fault. Bare rescue has no binding. */
    if (!emit(c, ZY_BC_POP, 0) || !generate(c, spec->as.attempt.rescue)) return false;
    patch(c, done);
    return true;
}

static bool attempt(Compiler *c, const ZyAstSpec *spec)
{
    if (!spec->as.attempt.ensure) return protected_body(c, spec);

    /* Emit ensure once, even when nested. Keep the pending return value
     * or original Fault in a GC-visible local while cleanup calls run. */
    Cleanup cleanup = {.loop = c->loop};
    for (size_t i = 0; i < EXIT_COUNT; i++) cleanup.exits[i] = UINT32_MAX;
    Cleanup *outer = c->cleanup;
    c->cleanup = &cleanup;
    bool ok = jump(c, ZY_BC_ATTEMPT, &cleanup.exits[RAISE]) && protected_body(c, spec);
    c->cleanup = outer;
    if (!ok) return false;

    size_t reason = c->chunk->fn.local_count++;
    size_t payload = c->chunk->fn.local_count++;
    uint32_t start = UINT32_MAX;
    for (ExitKind kind = FALLTHROUGH; kind < EXIT_COUNT; kind++) {
        if (kind != FALLTHROUGH && cleanup.exits[kind] == UINT32_MAX) continue;
        patch(c, cleanup.exits[kind]);
        if ((kind == RAISE || kind == GIVE) && !emit(c, ZY_BC_STORE, payload)) return false;
        if (!constant(c, ZY_BC_LOAD_CONST, zy_whole(kind)) ||
            !emit(c, ZY_BC_STORE, reason) || !jump(c, ZY_BC_JUMP, &start)) return false;
    }
    patch(c, start);
    /* Outside the protected range: a new fault supersedes the pending exit. */
    if (!generate(c, spec->as.attempt.ensure)) return false;
    for (ExitKind kind = RAISE; kind < EXIT_COUNT; kind++) {
        if (cleanup.exits[kind] == UINT32_MAX) continue;
        uint32_t next = UINT32_MAX;
        if (!emit(c, ZY_BC_LOAD, reason) || !constant(c, ZY_BC_LOAD_CONST, zy_whole(kind)) ||
            !emit(c, ZY_BC_EQ, 0) || !jump(c, ZY_BC_JUMP_IF_FALSE, &next)) return false;
        if (kind == RAISE || kind == GIVE) {
            if (!emit(c, ZY_BC_LOAD, payload) || !constant(c, ZY_BC_LOAD_CONST, zy_nil()) ||
                !emit(c, ZY_BC_STORE, payload)) return false;
        }
        if (kind == RAISE) {
            if (!emit(c, ZY_BC_TRIGGER, 0)) return false;
        } else if (!leave(c, kind)) return false;
        patch(c, next);
    }
    return true;
}

static bool generate(Compiler *c, const ZyAstNode *node)
{
    const ZyAstSpec *spec = zy_ast_view(node);
    switch (spec->kind) {
    case ZY_AST_MODULE:
    case ZY_AST_BLOCK:
        return expressions(c, spec->as.children);
    case ZY_AST_LIST:
    case ZY_AST_TUPLE:
    case ZY_AST_SET:
    case ZY_AST_MAP: {
        ZyOpcode op = spec->kind == ZY_AST_LIST ? ZY_BC_BUILD_LIST :
                      spec->kind == ZY_AST_TUPLE ? ZY_BC_BUILD_TUPLE :
                      spec->kind == ZY_AST_SET ? ZY_BC_BUILD_SET : ZY_BC_BUILD_MAP;
        size_t count = spec->as.children.count;
        return expressions(c, spec->as.children) && emit(c, op, op == ZY_BC_BUILD_MAP ? count / 2 : count);
    }
    case ZY_AST_SLICE: {
        const ZyAstNode *parts[] = {spec->as.slice.start, spec->as.slice.stop, spec->as.slice.step};
        if (!generate(c, spec->as.slice.object)) return false;
        for (size_t i = 0; i < 3; i++) {
            if (!(parts[i] ? generate(c, parts[i]) : constant(c, ZY_BC_LOAD_CONST, zy_nil())))
                return false;
        }
        return emit(c, ZY_BC_SLICE, 0);
    }
    case ZY_AST_INDEX:
        return generate(c, spec->as.index.object) && generate(c, spec->as.index.index) &&
               emit(c, ZY_BC_GET_INDEX, 0);
    case ZY_AST_LITERAL: {
        ZyValue value = zy_nil();
        return read_literal(c, spec->span, &value) && constant(c, ZY_BC_LOAD_CONST, value);
    }
    case ZY_AST_NAME:
        return load_name(c, spec->span);
    case ZY_AST_BLUEPRINT:
        return blueprint(c, spec);
    case ZY_AST_MEMBER:
        return generate(c, spec->as.member.object) &&
               name_operand(c, ZY_BC_GET_ATTR, spec->as.member.name);
    case ZY_AST_ATTEMPT:
        return attempt(c, spec);
    case ZY_AST_TRIGGER:
        return generate(c, spec->as.single.expr) && source_location(c, spec->span) &&
               emit(c, ZY_BC_SOURCE, 7) && emit(c, ZY_BC_TRIGGER, 0);
    case ZY_AST_UNARY:
        if (matches(c, spec->as.unary.op, "await")) {
            if (c->chunk != c->module->chunks && !zy_ast_view(c->function->node)->as.func.is_async)
                return zy_exec_error(c->error, spec->span.begin,
                                     "SyntaxError: await outside async function or module");
            return generate(c, spec->as.unary.operand) && source_location(c, spec->as.unary.op) &&
                   emit(c, ZY_BC_SOURCE, 5) && emit(c, ZY_BC_AWAIT, 0);
        }
        if (is_min_whole(c, spec)) return constant(c, ZY_BC_LOAD_CONST, zy_whole(INT64_MIN));
        return generate(c, spec->as.unary.operand) && operation(c, spec->as.unary.op, 1);
    case ZY_AST_BINARY:
        return binary(c, spec);
    case ZY_AST_ASSIGN:
        return assignment(c, spec);
    case ZY_AST_CALL:
        return call_expression(c, spec);
    case ZY_AST_FUNC:
        return load_function(c, node) && store_name(c, spec->as.func.name, NULL);
    case ZY_AST_GIVE:
        return generate(c, spec->as.single.expr) && leave(c, GIVE);
    case ZY_AST_EMIT:
        return generate(c, spec->as.single.expr) && emit(c, ZY_BC_EMIT, 0);
    case ZY_AST_EXPR_STMT:
        return generate(c, spec->as.single.expr) && emit(c, ZY_BC_POP, 0);
    case ZY_AST_USE:
        return name_operand(c, ZY_BC_IMPORT, spec->as.module_name) &&
               store_name(c, spec->as.module_name, NULL);
    case ZY_AST_WHEN:
        return conditional(c, spec);
    case ZY_AST_UNTIL:
        return until(c, spec);
    case ZY_AST_CYCLE:
        return cycle(c, spec);
    case ZY_AST_STOP:
        if (!c->loop) break;
        return leave(c, STOP);
    case ZY_AST_SKIP:
        if (!c->loop) break;
        return leave(c, SKIP);
    case ZY_AST_NULL:
        return true;
    default:
        break;
    }
    return zy_exec_error(c->error, spec->span.begin,
                         "CompileError: unsupported construct in execution v0.1");
}

static bool compile_chunk(Compiler *c, size_t index)
{
    const ZySemanticFunction *fn = &c->semantic->functions[index];
    const ZyAstSpec *spec = zy_ast_view(fn->node);
    if (index && fn->is_stream && spec->as.func.is_async) {
        return zy_exec_error(c->error, spec->span.begin,
                             "SyntaxError: emit in async function");
    }
    c->function = fn;
    c->chunk = &c->module->chunks[index];
    const char *name = "<module>";
    size_t length = strlen(name);
    if (index) {
        name = c->semantic->source + spec->as.func.name.begin;
        length = spec->as.func.name.end - spec->as.func.name.begin;
    }
    char *copy = malloc(length + 1);
    if (!copy) return zy_exec_error(c->error, spec->span.begin, "MemoryError: function name");
    memcpy(copy, name, length);
    copy[length] = '\0';
    c->chunk->fn = (ZyFunction){.name = copy, .arity = fn->arity, .local_count = fn->scope->count};
    if (!index) return generate(c, fn->node) && emit(c, ZY_BC_HALT, 0);
    for (size_t i = 0; i < fn->scope->capture_count; i++) {
        ZyCapture capture = fn->scope->captures[i];
        if (!emit(c, capture.from_local ? ZY_BC_CAPTURE_LOCAL : ZY_BC_CAPTURE_OUTER,
                  (size_t)capture.index)) return false;
    }
    if (spec->as.func.is_async && !emit(c, ZY_BC_ASYNC, 0)) return false;
    if (fn->is_stream && !emit(c, ZY_BC_STREAM, 0)) return false;
    /* CALL leaves the arguments in local slots. Check all of them before
     * the first statement, even when the body never reads a parameter. */
    for (size_t slot = 0; slot < fn->arity; slot++) {
        ZyType type;
        if (!slot_type(c, slot, &type)) return false;
        if (type != ZY_TYPE_DYNAMIC &&
            (!emit(c, ZY_BC_LOAD, slot) || !store_slot(c, slot, type, NULL))) return false;
    }
    if (!generate(c, spec->as.func.body)) return false;
    ZyAstList body = zy_ast_view(spec->as.func.body)->as.children;
    if (body.count && zy_ast_view(body.items[body.count - 1])->kind == ZY_AST_GIVE) return true;
    return constant(c, ZY_BC_LOAD_CONST, zy_nil()) && emit(c, ZY_BC_RETURN, 0);
}

static int compare_exports(const void *a, const void *b)
{
    return strcmp(((const ZyExport *)a)->name, ((const ZyExport *)b)->name);
}

/* Once all references have been resolved, transfer just the source names
 * from the module scope. Hidden cycle/ensure slots have no public name. */
static bool export_globals(Compiler *c)
{
    ZyScope *scope = c->semantic->functions[0].scope;
    if (!scope->count) return true;
    if (scope->count >= ZY_EXEC_MAX_SLOTS)
        return zy_exec_error(c->error, 0, "CompileError: too many module bindings");
    ZyExport *exports = malloc(scope->count * sizeof *exports);
    if (!exports) return zy_exec_error(c->error, 0, "MemoryError: module exports");
    for (size_t i = 0; i < scope->count; i++) {
        exports[i] = (ZyExport){scope->symbols[i].name, (uint32_t)i};
        scope->symbols[i].name = NULL;
    }
    qsort(exports, scope->count, sizeof *exports, compare_exports);
    c->module->exports = exports;
    c->module->export_count = scope->count;
    return true;
}

static const char *semantic_error(ZySemanticStatus status)
{
    switch (status) {
    case ZY_SEMANTIC_NO_MEMORY: return "MemoryError: semantic analysis";
    case ZY_SEMANTIC_TOO_DEEP: return "CompileError: nesting limit";
    case ZY_SEMANTIC_UNKNOWN_NAME: return "NameError: unknown name";
    case ZY_SEMANTIC_DUPLICATE_PARAM: return "NameError: duplicate parameter";
    case ZY_SEMANTIC_GIVE_OUTSIDE_FUNC: return "SyntaxError: give outside function";
    case ZY_SEMANTIC_EMIT_OUTSIDE_FUNC: return "SyntaxError: emit outside function";
    case ZY_SEMANTIC_GIVE_IN_STREAM: return "SyntaxError: give in stream";
    case ZY_SEMANTIC_STOP_OUTSIDE_CYCLE: return "SyntaxError: stop outside loop";
    case ZY_SEMANTIC_SKIP_OUTSIDE_CYCLE: return "SyntaxError: skip outside loop";
    case ZY_SEMANTIC_SEALED_REASSIGNED: return "NameError: reassignment of sealed name";
    case ZY_SEMANTIC_SEAL_DECLARED: return "NameError: seal requires a new name";
    case ZY_SEMANTIC_BLUEPRINT_BODY: return "SyntaxError: invalid blueprint body";
    case ZY_SEMANTIC_METHOD_THIS: return "SyntaxError: expected this parameter";
    case ZY_SEMANTIC_LEAVES_ENSURE: return "SyntaxError: cannot leave ensure";
    case ZY_SEMANTIC_OCTET_RANGE: return "OverflowError: octet literal out of range (0..255)";
    case ZY_SEMANTIC_TYPE_ARGUMENT:
        return "TypeError: expected vector[T] with a concrete element type";
    default: return "CompileError: invalid AST or source";
    }
}

ZyBytecode *zy_compile_ast(const ZyAstNode *root, const char *source,
                           size_t length, ZyExecError *error)
{
    return zy_compile_typed_ast(root, source, length, NULL, NULL, error);
}

ZyBytecode *zy_compile_typed_ast(const ZyAstNode *root, const char *source, size_t length,
                                ZyBindingType binding_type, const void *context, ZyExecError *error)
{
    if (length > ZY_EXEC_MAX_BYTES) {
        zy_exec_error(error, 0, "CompileError: oversized input");
        return NULL;
    }
    ZySemantic semantic;
    ZySemanticStatus status = zy_semantic_analyze(&semantic, root, source, length);
    Compiler c = {.semantic = &semantic, .error = error,
                  .binding_type = binding_type, .type_context = context};
    ZyItemType key = zy_value_item_type();
    key.equal = same_constant;
    if (status == ZY_SEMANTIC_UNKNOWN_TYPE || status == ZY_SEMANTIC_TYPE_CONFLICT) {
        ZySourceSpan span = semantic.error;
        size_t n = span.end - span.begin;
        zy_exec_error(error, span.begin, "TypeError: %s '%.*s'",
                      status == ZY_SEMANTIC_UNKNOWN_TYPE ? "unknown type" : "conflicting type annotation",
                      (int)(n < 80 ? n : 80), source + span.begin);
    } else if (status == ZY_SEMANTIC_TYPE_MISMATCH) {
        zy_exec_error(error, semantic.error.begin, "TypeError: expected %s, got %s",
                      zy_type_name(semantic.expected), zy_type_name(semantic.found));
    } else if (status != ZY_SEMANTIC_OK) {
        zy_exec_error(error, semantic.error.begin, "%s", semantic_error(status));
    } else if (zy_map_new(key, sizeof(uint32_t), &c.indices) != ZY_COLL_OK) {
        zy_exec_error(error, 0, "MemoryError: constant index");
    } else {
        c.source = (ZySource){source, length, zy_ast_view(root)->span.file_id};
        c.module = zy_bytecode_new(semantic.count, error);
        bool ok = c.module != NULL;
        for (size_t i = 0; ok && i < semantic.count; i++) ok = compile_chunk(&c, i);
        if (!ok || !export_globals(&c) || !zy_validate(c.module, error)) {
            zy_bytecode_free(c.module);
            c.module = NULL;
        }
    }
    zy_map_free(c.indices);
    zy_semantic_free(&semantic);
    return c.module;
}

ZyBytecode *zy_compile_source(const char *source, size_t length, ZyExecError *error)
{
    if (!source && length == 0) source = "";
    ZyAstArena *arena = zy_arena_create(zy_default_allocator(), 0);
    if (!arena) {
        zy_exec_error(error, 0, "MemoryError: AST arena");
        return NULL;
    }
    const ZyAstNode *root = zy_parse_source(arena, source, length, error);
    ZyBytecode *module = root ? zy_compile_ast(root, source, length, error) : NULL;
    zy_arena_destroy(arena);
    return module;
}
