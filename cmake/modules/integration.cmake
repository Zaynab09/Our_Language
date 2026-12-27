# Code and tests that join several modules.
# Owners: Ibrohim (GC roots), Shohrux (async frames)
if(TARGET zy_async AND TARGET zy_closure)
    zy_add_library(zy_runtime_roots
        SOURCES prototypes/memory/runtime_roots.c LINK zy_async zy_closure)
    target_include_directories(zy_runtime_roots PUBLIC "${PROJECT_SOURCE_DIR}/prototypes/memory")
else()
    zy_skip("GC roots" "need the async, functions and value modules")
    return()
endif()

if(EXISTS "${PROJECT_SOURCE_DIR}/prototypes/async/async_frame.c")
    zy_add_library(zy_async_frame
        SOURCES prototypes/async/async_frame.c LINK zy_runtime_roots)
    if(BUILD_TESTING)
        zy_add_test(integration.async_frame
            SOURCES prototypes/async/test_async_frame.c LINK zy_async_frame)
        zy_add_test(async.stress
            SOURCES prototypes/async/test_stress.c LINK zy_async_frame)
        if(TARGET zy_execution)
            zy_add_test(async.vm
                SOURCES prototypes/async/test_async_vm.c LINK zy_execution
                ARGS async-vm-test.zybc)
        else()
            zy_skip(async.vm "needs the execution module")
        endif()
    endif()
else()
    zy_skip(integration.async_frame "needs async_frame.c")
endif()

if(NOT BUILD_TESTING)
    return()
endif()

if(TARGET zy_iteration)
    zy_add_test(integration.runtime_roots
        SOURCES tests/memory/tracker.c tests/memory/integration/test_runtime_roots.c
        LINK zy_runtime_roots zy_iteration)
    zy_add_test(integration.generator_roots
        SOURCES prototypes/memory/generator_roots.c tests/memory/tracker.c
                tests/memory/integration/test_generator_roots.c
        LINK zy_runtime_roots zy_iteration)
else()
    zy_skip("iterator and generator roots" "need the iteration module")
endif()

# Both CLI suites work without the GNU linker allocation wrappers.
if(TARGET zyron)
    set(zy_rescue_dir "${PROJECT_SOURCE_DIR}/prototypes/async/rescue_e2e")
    if(EXISTS "${zy_rescue_dir}/run.sh" AND EXISTS "${zy_rescue_dir}/check-cancel.sh"
            AND EXISTS "${zy_rescue_dir}/timeout.sh")
        add_test(NAME async.rescue_programs COMMAND bash "${zy_rescue_dir}/run.sh" "$<TARGET_FILE:zyron>")
        add_test(NAME async.cancellation COMMAND bash "${zy_rescue_dir}/check-cancel.sh" "$<TARGET_FILE:zyron>")
        set_tests_properties(async.rescue_programs async.cancellation PROPERTIES TIMEOUT 120)
    else()
        zy_skip("async CLI tests" "need the rescue and cancellation scripts")
    endif()
endif()

if(APPLE)
    zy_skip("allocation tests" "the linker has no --wrap")
    return()
endif()
set(zy_wrap_all malloc calloc realloc free)

# Lexer, parser, AST and semantic analyzer on one source text.
if(TARGET zy_lexer AND TARGET zy_parser AND TARGET zy_semantic)
    zy_add_test(integration.front_end
        SOURCES ${zy_memory_sources} ${zy_collections_sources} ${zy_value_sources}
                src/lexer/lexer.c
                prototypes/parser/pratt.c prototypes/parser/descent.c prototypes/ast/ast.c
                src/compiler/symtable.c src/compiler/semantic.c
                tests/support/alloc.c tests/memory/integration/test_semantic_memory.c
        INCLUDE tests prototypes/parser prototypes/ast
        DEFINE ZY_AST_WITH_MEMORY
        LINK m
        WRAP ${zy_wrap_all})
else()
    zy_skip(integration.front_end "needs the lexer, parser, ast and functions modules")
endif()

if(TARGET zy_collections AND TARGET zy_iteration)
    zy_add_test(integration.collection_roots
        SOURCES ${zy_memory_sources} ${zy_collections_sources} ${zy_value_sources}
                ${zy_iteration_sources} prototypes/async/async.c
                src/vm/frame.c src/vm/suspend.c src/runtime/closure.c
                prototypes/memory/runtime_roots.c prototypes/memory/collection_roots.c
                prototypes/memory/value_items.c
                tests/support/alloc.c tests/memory/integration/test_collection_roots.c
        INCLUDE tests prototypes/async prototypes/memory
        LINK m
        WRAP ${zy_wrap_all})
else()
    zy_skip(integration.collection_roots "needs the collections and iteration modules")
endif()

# The VM with a garbage collection between almost all instructions.
if(TARGET zy_execution)
    zy_add_test(integration.vm_roots
        SOURCES src/vm/vm.c tests/support/alloc.c tests/memory/integration/test_vm_roots.c
        INCLUDE tests
        DEFINE ZY_EXEC_GC_BUDGET=1
        LINK zy_execution
        WRAP ${zy_wrap_all})
else()
    zy_skip(integration.vm_roots "needs the execution module")
endif()
