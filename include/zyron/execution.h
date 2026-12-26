#ifndef ZYRON_EXECUTION_H
#define ZYRON_EXECUTION_H

#include "ast.h"
#include "memory/arena.h"
#include "zyron/frame.h"
#include "zyron/text.h"
#include "zyron/type.h"

#include <stdio.h>

#define ZY_EXEC_MAX_BYTES (16u * 1024u * 1024u)
#define ZY_EXEC_MAX_SLOTS 65536u
#define ZY_EXEC_MAX_CONSTANTS 65536u
#define ZY_EXEC_MAX_CHUNKS 4096u
#define ZY_EXEC_MAX_MODULES 256u
#define ZY_EXEC_MAX_TASKS 512u

typedef struct {
    size_t offset;
    char message[512];
} ZyExecError;

/* All APIs report failure as false or NULL. offset is a zero-based byte
 * position within the source, file or current instruction stream. */
bool zy_exec_error(ZyExecError *error, size_t offset, const char *format, ...);

typedef struct {
    ZyFunction fn; /* first member: a running frame points here */
    uint8_t *code;
    size_t size, capacity;
    size_t max_stack; /* temporary slots, computed by the validator */
    size_t rescue_count; /* ATTEMPT instructions, computed by the validator */
    /* Derived from the bytecode prefix, never borrowed from the compiler. */
    size_t entry, capture_count;
    size_t parent_locals, parent_captures; /* minimum slots required by LOAD_FUNC */
    bool is_async, has_await, is_stream, has_import;
} ZyChunk;

typedef struct {
    char *name;
    uint32_t slot;
} ZyExport;

typedef struct {
    ZyHeap *heap;
    ZyValue *constants;
    size_t constant_count, constant_capacity;
    ZyChunk *chunks; /* [0] is module code, its locals are globals */
    size_t chunk_count;
    ZyExport *exports; /* sorted source names, excluding compiler temporaries */
    size_t export_count;
} ZyBytecode;

/* A module owns its heap, constants and all chunk storage (including names).
 * Chunks stay at stable addresses for the lifetime of the module. */
ZyBytecode *zy_bytecode_new(size_t chunk_count, ZyExecError *error);
void zy_bytecode_free(ZyBytecode *module);
uint32_t zy_read_u32(const uint8_t *p);
void zy_write_u32(uint8_t *p, uint32_t n);
bool zy_validate(ZyBytecode *module, ZyExecError *error);
bool zy_bytecode_write(FILE *out, ZyBytecode *module, ZyExecError *error);
ZyBytecode *zy_bytecode_read(FILE *in, ZyExecError *error);
bool zy_disassemble(FILE *out, ZyBytecode *module, ZyExecError *error);

/* The AST borrows the source. Compiled code never retains either of them. */
const ZyAstNode *zy_parse_source(ZyAstArena *arena, const char *source,
                                 size_t length, ZyExecError *error);
ZyBytecode *zy_compile_ast(const ZyAstNode *root, const char *source,
                           size_t length, ZyExecError *error);
/* Optional fallback for names without a source annotation. An explicit
 * annotation (including dynamic) always wins. Return ZY_TYPE_DYNAMIC for
 * unknown names. The owning MODULE or FUNC and the name are borrowed. */
typedef ZyType (*ZyBindingType)(const void *context, const ZyAstNode *owner, const char *name);
ZyBytecode *zy_compile_typed_ast(const ZyAstNode *root, const char *source, size_t length,
                                ZyBindingType binding_type, const void *context, ZyExecError *error);
ZyBytecode *zy_compile_source(const char *source, size_t length, ZyExecError *error);

/* One synchronous run on the heap's owner thread. The loader initializes
 * each module once and returns a stable ID below ZY_EXEC_MAX_MODULES.
 * Different spellings of the same path must share an ID. */
typedef bool (*ZyImport)(void *context, const char *name, size_t *id, ZyExecError *error);
bool zy_vm_run(ZyBytecode *module, FILE *out, ZyImport import_module,
               void *context, ZyExecError *error);

/* Linked execution. The resolver only loads code. Return the same code
 * pointer for every alias, including a cycle back to the entry module.
 * Both fields are borrowed through the end of zy_vm_execute. The VM
 * initializes modules once per run and owns their live bindings. */
typedef struct {
    ZyBytecode *code;
    const char *path;
} ZyModuleSource;
typedef bool (*ZyModuleLoader)(void *context, const ZyBytecode *from, const char *name,
                               ZyModuleSource *result, ZyExecError *error);
bool zy_vm_execute(ZyBytecode *module, FILE *in, FILE *out, ZyModuleLoader load,
                   void *context, ZyExecError *error);

#endif
