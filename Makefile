# Standalone execution build while the remaining team modules await merge.
BUILD := build
DEPS := build/deps
OBJ := $(BUILD)/obj
INCLUDES := -DZY_AST_WITH_MEMORY -Iinclude -I$(DEPS)/include \
            -I$(DEPS)/prototypes/ast -I$(DEPS)/prototypes/parser \
            -I$(DEPS)/prototypes/classes -Imodules/metaclasses/include \
            -I$(DEPS)/prototypes/async -Iprototypes/memory
WARNINGS := -std=c17 -pedantic-errors -Wall -Wextra -Werror -Wconversion -Wshadow
CFLAGS ?= -O2
SANITIZE ?= address,undefined
SAN_DIR := $(if $(filter undefined,$(SANITIZE)),ubsan,sanitize)
SAN_FLAGS := -O1 -g -fsanitize=$(SANITIZE) -fno-omit-frame-pointer \
             -fno-sanitize-recover=all -DZY_EXEC_GC_BUDGET=1

team := $(addprefix $(DEPS)/,prototypes/ast/ast.c prototypes/parser/pratt.c \
        prototypes/parser/descent.c src/compiler/semantic.c src/compiler/symtable.c \
        src/vm/frame.c src/vm/suspend.c src/runtime/closure.c)
async := $(DEPS)/prototypes/async/async.c $(DEPS)/prototypes/async/async_frame.c \
         prototypes/memory/runtime_roots.c
iteration := $(addprefix $(DEPS)/src/runtime/,iterator.c iterator_value.c generator.c) \
             prototypes/memory/collection_roots.c prototypes/memory/value_items.c
classes := $(DEPS)/prototypes/classes/classes.c \
           $(addprefix modules/metaclasses/src/,class_factory.c umed_adapter.c \
             diagnostic.c value_diagnostic.c fault.c async_rescue.c)
value := src/runtime/value.c src/runtime/collection.c src/runtime/conversion.c \
         src/runtime/number.c src/runtime/operations.c src/runtime/show.c \
         src/runtime/text.c src/runtime/type.c
shared := $(team) $(value) src/lexer/lexer.c src/memory/allocator.c src/memory/arena.c \
          src/memory/heap.c src/memory/gc.c src/collections/sequence.c \
          src/collections/span.c src/collections/table.c
execution := src/bytecode/chunk.c src/bytecode/validator.c src/bytecode/file.c \
             src/bytecode/disasm.c src/compiler/frontend.c src/compiler/codegen.c \
             src/vm/vm.c src/vm/blueprint.c src/vm/tasks.c src/vm/iteration.c
cli := src/cli/main.c src/cli/loader.c
parser_test := $(DEPS)/tests/integration/test_parser_semantic.c
semantic_test := $(DEPS)/tests/test_semantic.c
units := test_execution test_file test_validator test_metaclasses test_async
tests := $(addprefix tests/execution/,$(addsuffix .c,$(units))) $(parser_test) $(semantic_test)
programs := $(addprefix $(BUILD)/,zyron test_parser_semantic test_semantic $(units))
objects = $(patsubst %.c,$(OBJ)/%.o,$(1))
core := $(call objects,$(shared) $(classes) $(async) $(iteration) $(execution))

.PHONY: all test sanitize
.DELETE_ON_ERROR:
all: $(BUILD)/zyron

test: $(programs)
	$(BUILD)/test_semantic
	$(BUILD)/test_parser_semantic
	$(BUILD)/test_execution
	$(BUILD)/test_file
	$(BUILD)/test_validator
	$(BUILD)/test_metaclasses
	$(BUILD)/test_async
	sh tests/execution/test_cli.sh $(BUILD)/zyron
	sh tests/execution/test_programs.sh $(BUILD)/zyron
	@echo "PASS  execution, bytecode, validator and CLI"

sanitize:
	$(MAKE) BUILD=$(BUILD)/$(SAN_DIR) CFLAGS="$(SAN_FLAGS)" test

$(BUILD)/zyron: $(core) $(call objects,$(cli))
$(addprefix $(BUILD)/,$(units)): $(BUILD)/%: $(core) $(OBJ)/tests/execution/%.o
$(BUILD)/test_parser_semantic: $(call objects,$(shared) $(parser_test))
$(BUILD)/test_semantic: $(call objects,$(shared) $(semantic_test))

$(programs):
	$(CC) $(CFLAGS) $(LDFLAGS) $^ $(LDLIBS) -lm -o $@

$(DEPS)/.ready: tools/execution-deps.sh
	sh $<

# Declare generated sources even when the checkout has no build directory yet.
$(filter $(DEPS)/%,$(shared) $(classes) $(async) $(iteration) $(tests)): | $(DEPS)/.ready

# Tests use assert even when the caller selects release flags.
$(call objects,$(tests)): private_flags := -UNDEBUG

# Clang warns about the assertion idiom assert(!"message") in this snapshot.
ifneq (,$(findstring clang,$(shell $(CC) --version)))
$(OBJ)/src/runtime/type.o: WARNINGS += -Wno-string-conversion
endif

$(OBJ)/%.o: %.c Makefile $(DEPS)/.ready
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(INCLUDES) $(WARNINGS) $(CFLAGS) $(private_flags) -MMD -MP -c $< -o $@

-include $(patsubst %.c,$(OBJ)/%.d,$(shared) $(classes) $(async) $(iteration) $(execution) $(cli) $(tests))
