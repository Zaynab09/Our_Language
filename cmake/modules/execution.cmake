# Owner: Yusuf (feature/execution)
# Register after the parser, functions and classes modules.
set(zy_execution_deps zy_parser zy_semantic zy_closure zy_ast zy_lexer zy_frame
                      zy_classes zy_value zy_memory zy_collections zy_iteration)
foreach(dep IN LISTS zy_execution_deps)
    if(NOT TARGET ${dep})
        zy_skip(execution "needs ${dep}")
        return()
    endif()
endforeach()

# The common build registers these libraries after execution so that it can
# also link the scheduler's VM tests. CMake resolves the targets at generation.
foreach(source IN ITEMS modules/metaclasses/src/async_rescue.c
                        prototypes/async/async_frame.c prototypes/memory/runtime_roots.c)
    if(NOT EXISTS "${PROJECT_SOURCE_DIR}/${source}")
        zy_skip(execution "needs ${source}")
        return()
    endif()
endforeach()
list(PREPEND zy_execution_deps zyron_metaclasses zy_async_frame)

zy_add_library(zy_execution
    SOURCES src/bytecode/chunk.c src/bytecode/validator.c src/bytecode/file.c
            src/bytecode/disasm.c src/compiler/frontend.c src/compiler/codegen.c
            src/vm/vm.c src/vm/blueprint.c src/vm/tasks.c src/vm/iteration.c
            src/vm/builtins.c src/vm/collections.c src/vm/modules.c
            prototypes/memory/collection_roots.c prototypes/memory/value_items.c
    LINK ${zy_execution_deps})

if(ZYRON_SANITIZE)
    target_compile_definitions(zy_execution PRIVATE ZY_EXEC_GC_BUDGET=1)
endif()

if(BUILD_TESTING)
    zy_add_test(execution.pipeline SOURCES tests/execution/test_execution.c LINK zy_execution)
    zy_add_test(execution.file SOURCES tests/execution/test_file.c LINK zy_execution)
    zy_add_test(execution.validator SOURCES tests/execution/test_validator.c LINK zy_execution)
    zy_add_test(execution.metaclasses SOURCES tests/execution/test_metaclasses.c LINK zy_execution)
    zy_add_test(execution.modules SOURCES tests/execution/test_modules.c LINK zy_execution)
    zy_add_test(execution.async SOURCES tests/execution/test_async.c LINK zy_execution)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        zy_add_test(execution.async_oom
            SOURCES tests/execution/test_async_oom.c tests/support/alloc.c
            INCLUDE tests LINK zy_execution WRAP malloc calloc realloc free)
    endif()
endif()

# The prototype loader uses realpath and the CLI saves files via mkstemp.
if(UNIX)
    add_executable(zyron src/cli/main.c src/cli/loader.c)
    target_link_libraries(zyron PRIVATE zy_options zy_execution)
    if(BUILD_TESTING)
        add_test(NAME execution.cli COMMAND sh "${PROJECT_SOURCE_DIR}/tests/execution/test_cli.sh"
                 "$<TARGET_FILE:zyron>")
        add_test(NAME execution.programs COMMAND sh "${PROJECT_SOURCE_DIR}/tests/execution/test_programs.sh"
                 "$<TARGET_FILE:zyron>")
        # LeakSanitizer exits once per CLI process in each .zy round trip.
        set_tests_properties(execution.cli execution.programs PROPERTIES TIMEOUT 120)
    endif()
else()
    zy_skip(execution.cli "needs POSIX file APIs")
endif()
