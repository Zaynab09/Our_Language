# Build the same in-tree parser, semantic analyzer and runtime as CMake.
BUILD := build
OBJ := $(BUILD)/obj
INCLUDES := -DZY_AST_WITH_MEMORY -Iinclude -Iprototypes/ast -Iprototypes/parser \
            -Iprototypes/classes -Imodules/metaclasses/include \
            -Iprototypes/async -Iprototypes/memory
WARNINGS := -std=c17 -pedantic-errors -Wall -Wextra -Werror -Wconversion -Wshadow
CFLAGS ?= -O2
SANITIZE ?= address,undefined
SAN_DIR := $(if $(filter undefined,$(SANITIZE)),ubsan,sanitize)
SAN_FLAGS := -O1 -g -fsanitize=$(SANITIZE) -fno-omit-frame-pointer \
             -fno-sanitize-recover=all -DZY_EXEC_GC_BUDGET=1

team := prototypes/ast/ast.c prototypes/parser/pratt.c \
        prototypes/parser/descent.c src/compiler/semantic.c src/compiler/symtable.c \
        src/vm/frame.c src/vm/suspend.c src/runtime/closure.c
async := prototypes/async/async.c prototypes/async/async_frame.c \
         prototypes/memory/runtime_roots.c
iteration := $(addprefix src/runtime/,iterator.c iterator_value.c generator.c) \
             prototypes/memory/collection_roots.c prototypes/memory/value_items.c
classes := prototypes/classes/classes.c \
           $(addprefix modules/metaclasses/src/,class_factory.c umed_adapter.c \
             diagnostic.c value_diagnostic.c fault.c async_rescue.c)
value := src/runtime/value.c src/runtime/collection.c src/runtime/conversion.c \
         src/runtime/number.c src/runtime/operations.c src/runtime/show.c \
         src/runtime/text.c src/runtime/type.c
lexer := src/lexer/lexer.c src/lexer/literal.c
shared := $(team) $(value) $(lexer) src/memory/allocator.c src/memory/arena.c \
          src/memory/heap.c src/memory/gc.c src/collections/sequence.c \
          src/collections/span.c src/collections/table.c
execution := src/bytecode/chunk.c src/bytecode/validator.c src/bytecode/file.c \
             src/bytecode/disasm.c src/compiler/frontend.c src/compiler/codegen.c \
             src/vm/vm.c src/vm/blueprint.c src/vm/tasks.c src/vm/iteration.c \
             src/vm/builtins.c src/vm/collections.c src/vm/modules.c
cli := src/cli/main.c src/cli/loader.c
parser_test := tests/integration/test_parser_semantic.c
semantic_test := tests/test_semantic.c
units := test_execution test_file test_validator test_metaclasses test_async test_modules
literal_test := tests/lexer/test_literal.c
tests := $(addprefix tests/execution/,$(addsuffix .c,$(units))) $(parser_test) $(semantic_test) $(literal_test)
programs := $(addprefix $(BUILD)/,zyron test_literal test_parser_semantic test_semantic $(units))
objects = $(patsubst %.c,$(OBJ)/%.o,$(1))
core := $(call objects,$(shared) $(classes) $(async) $(iteration) $(execution))

.PHONY: all test sanitize
.DELETE_ON_ERROR:
all: $(BUILD)/zyron

test: $(programs)
	$(BUILD)/test_literal
	$(BUILD)/test_semantic
	$(BUILD)/test_parser_semantic
	$(BUILD)/test_execution
	$(BUILD)/test_file
	$(BUILD)/test_validator
	$(BUILD)/test_metaclasses
	$(BUILD)/test_async
	$(BUILD)/test_modules
	sh tests/execution/test_cli.sh $(BUILD)/zyron
	sh tests/execution/test_programs.sh $(BUILD)/zyron
	@echo "PASS  execution, bytecode, validator and CLI"

sanitize:
	$(MAKE) BUILD=$(BUILD)/$(SAN_DIR) CFLAGS="$(SAN_FLAGS)" test

$(BUILD)/zyron: $(core) $(call objects,$(cli))
$(BUILD)/test_literal: $(call objects,$(lexer) $(literal_test))
$(addprefix $(BUILD)/,$(units)): $(BUILD)/%: $(core) $(OBJ)/tests/execution/%.o
$(BUILD)/test_parser_semantic: $(call objects,$(shared) $(parser_test))
$(BUILD)/test_semantic: $(call objects,$(shared) $(semantic_test))

$(programs):
	$(CC) $(CFLAGS) $(LDFLAGS) $^ $(LDLIBS) -lm -o $@

# Tests use assert even when the caller selects release flags.
$(call objects,$(tests)): private_flags := -UNDEBUG
$(call objects,$(literal_test)): private_flags += -Itests -DZY_LITERAL_TEST_MAIN

# Clang warns about the assertion idiom assert(!"message") in this snapshot.
ifneq (,$(findstring clang,$(shell $(CC) --version)))
$(OBJ)/src/runtime/type.o: WARNINGS += -Wno-string-conversion
endif

$(OBJ)/%.o: %.c Makefile
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(INCLUDES) $(WARNINGS) $(CFLAGS) $(private_flags) -MMD -MP -c $< -o $@

-include $(patsubst %.c,$(OBJ)/%.d,$(shared) $(classes) $(async) $(iteration) $(execution) $(cli) $(tests))
