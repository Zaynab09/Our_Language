cmake_minimum_required(VERSION 3.21)
project(zyron_metaclasses LANGUAGES C)

# Standalone build for this feature branch; the team owns the root build.
add_library(zyron_metaclasses STATIC
    src/diagnostic.c
    src/type_protocol.c
    src/class_factory.c
)
target_include_directories(zyron_metaclasses PUBLIC include)
set_target_properties(zyron_metaclasses PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)

# Integrate with the shared Value header when it is available.
# No duplicate production enum is maintained in this module.
set(ZYRON_VALUE_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../include"
    CACHE PATH "Directory containing the shared zyron/value.h and its dependencies")
if(EXISTS "${ZYRON_VALUE_INCLUDE_DIR}/zyron/value.h")
    target_sources(zyron_metaclasses PRIVATE src/value_diagnostic.c src/fault.c)
    target_include_directories(zyron_metaclasses PUBLIC "${ZYRON_VALUE_INCLUDE_DIR}")
    if(EXISTS "${ZYRON_VALUE_INCLUDE_DIR}/zyron/type.h")
        target_sources(zyron_metaclasses PRIVATE src/type_adapter.c)
        set(ZYRON_REAL_TYPE_API TRUE)
    endif()
    set(ZYRON_REAL_VALUE_API TRUE)
else()
    set(ZYRON_REAL_VALUE_API FALSE)
    message(STATUS "Shared Value API not present: adapter only built in standalone tests")
endif()

# Umed keeps his public class API in prototypes/classes until shared integration.
set(ZYRON_UMED_CLASS_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../prototypes/classes"
    CACHE PATH "Directory containing Umed's classes.h")
if(ZYRON_REAL_VALUE_API AND EXISTS "${ZYRON_VALUE_INCLUDE_DIR}/memory/gc.h"
        AND EXISTS "${ZYRON_UMED_CLASS_INCLUDE_DIR}/classes.h")
    target_sources(zyron_metaclasses PRIVATE src/umed_adapter.c)
    target_include_directories(zyron_metaclasses PUBLIC "${ZYRON_UMED_CLASS_INCLUDE_DIR}")
    set(ZYRON_REAL_UMED_API TRUE)
endif()

# Optional async bridge: real typed scheduler, frame and GC contracts only.
set(ZYRON_FUNCTIONS_SOURCE_ROOT "" CACHE PATH "Checkout of Behruz's functions branch")
set(ZYRON_ASYNC_SOURCE_ROOT "" CACHE PATH "Checkout of Shohrux's async branch")
if(ZYRON_REAL_VALUE_API AND ZYRON_FUNCTIONS_SOURCE_ROOT AND ZYRON_ASYNC_SOURCE_ROOT
        AND EXISTS "${ZYRON_FUNCTIONS_SOURCE_ROOT}/include/zyron/frame.h"
        AND EXISTS "${ZYRON_ASYNC_SOURCE_ROOT}/prototypes/async/async_frame.h")
    target_sources(zyron_metaclasses PRIVATE src/async_rescue.c)
    target_include_directories(zyron_metaclasses PUBLIC
        "${ZYRON_FUNCTIONS_SOURCE_ROOT}/include"
        "${ZYRON_ASYNC_SOURCE_ROOT}/prototypes/async"
        "${ZYRON_ASYNC_SOURCE_ROOT}/prototypes/memory")
    set(ZYRON_REAL_ASYNC_API TRUE)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(zyron_metaclasses_tests tests/test_metaclasses.c)
    target_link_libraries(zyron_metaclasses_tests PRIVATE zyron_metaclasses)
    if(NOT ZYRON_REAL_VALUE_API)
        target_sources(zyron_metaclasses_tests PRIVATE src/value_diagnostic.c)
        target_include_directories(zyron_metaclasses_tests PRIVATE tests/fixtures)
    endif()
    set_target_properties(zyron_metaclasses_tests PROPERTIES
        C_STANDARD 17 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    foreach(case diagnostic diagnostic_boundaries types type_boundaries factory factory_boundaries value_status)
        add_test(NAME metaclasses.${case} COMMAND zyron_metaclasses_tests ${case})
    endforeach()
    # The fault unit tests intentionally use only test fixtures, not real GC.
    add_executable(zyron_fault_tests tests/test_fault.c tests/fixtures/mock_runtime.c
        src/fault.c src/diagnostic.c src/value_diagnostic.c)
    target_include_directories(zyron_fault_tests PRIVATE include tests/fixtures)
    set_target_properties(zyron_fault_tests PROPERTIES
        C_STANDARD 17 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    foreach(fault_case fault_create fault_trigger fault_value)
        add_test(NAME metaclasses.${fault_case} COMMAND zyron_fault_tests ${fault_case})
    endforeach()
    # Exercise the adapter against test doubles, never use those in production.
    add_executable(zyron_type_adapter_tests tests/test_type_adapter.c
        tests/fixtures/mock_type.c src/type_protocol.c src/type_adapter.c
        src/diagnostic.c src/value_diagnostic.c)
    target_include_directories(zyron_type_adapter_tests PRIVATE include tests/fixtures)
    set_target_properties(zyron_type_adapter_tests PROPERTIES
        C_STANDARD 17 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    foreach(type_case type_bridge implicit_conversion literal_conversion)
        add_test(NAME metaclasses.${type_case} COMMAND zyron_type_adapter_tests ${type_case})
    endforeach()
    # Optional integration tests: actual shared implementation and dependencies.
    set(ZYRON_TYPE_RUNTIME_LIBRARIES "" CACHE STRING "Real Value API libraries/targets (including dependencies)")
    set(ZYRON_UMED_RUNTIME_LIBRARIES "" CACHE STRING "Real Umed and GC library targets")
    if(ZYRON_REAL_TYPE_API AND ZYRON_TYPE_RUNTIME_LIBRARIES)
        add_executable(zyron_type_integration_tests tests/test_type_adapter.c)
        target_link_libraries(zyron_type_integration_tests PRIVATE zyron_metaclasses ${ZYRON_TYPE_RUNTIME_LIBRARIES})
        set_target_properties(zyron_type_integration_tests PROPERTIES
            C_STANDARD 17 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
        add_test(NAME metaclasses.type_real_integration COMMAND zyron_type_integration_tests)
    endif()
    # Behruz's actual frame code + shared Value/GC, no fixture include paths.
    if(ZYRON_REAL_VALUE_API AND ZYRON_TYPE_RUNTIME_LIBRARIES AND ZYRON_FUNCTIONS_SOURCE_ROOT)
        add_executable(zyron_fault_integration_tests tests/test_runtime_integration.c
            "${ZYRON_FUNCTIONS_SOURCE_ROOT}/src/vm/frame.c")
        target_include_directories(zyron_fault_integration_tests PRIVATE
            "${ZYRON_FUNCTIONS_SOURCE_ROOT}/include")
        target_link_libraries(zyron_fault_integration_tests PRIVATE
            zyron_metaclasses ${ZYRON_TYPE_RUNTIME_LIBRARIES})
        set_target_properties(zyron_fault_integration_tests PROPERTIES
            C_STANDARD 17 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
        add_test(NAME metaclasses.real_value_faults COMMAND zyron_fault_integration_tests real_value_faults)
        add_test(NAME metaclasses.real_trigger_unwind COMMAND zyron_fault_integration_tests real_trigger_unwind)
        add_test(NAME metaclasses.real_oom COMMAND zyron_fault_integration_tests real_oom)
        if(ZYRON_REAL_UMED_API AND ZYRON_UMED_RUNTIME_LIBRARIES)
            target_compile_definitions(zyron_fault_integration_tests PRIVATE ZYRON_REAL_CLASS_FAULT_TEST=1)
            target_link_libraries(zyron_fault_integration_tests PRIVATE ${ZYRON_UMED_RUNTIME_LIBRARIES})
            add_test(NAME metaclasses.real_hook_fault_rollback COMMAND zyron_fault_integration_tests real_hook_fault_rollback)
        endif()
    endif()
    if(ZYRON_REAL_ASYNC_API AND ZYRON_TYPE_RUNTIME_LIBRARIES)
        add_executable(zyron_async_rescue_tests tests/test_async_rescue.c
            "${ZYRON_ASYNC_SOURCE_ROOT}/prototypes/async/async.c"
            "${ZYRON_ASYNC_SOURCE_ROOT}/prototypes/async/async_frame.c"
            "${ZYRON_ASYNC_SOURCE_ROOT}/prototypes/memory/runtime_roots.c"
            "${ZYRON_FUNCTIONS_SOURCE_ROOT}/src/vm/frame.c"
            "${ZYRON_FUNCTIONS_SOURCE_ROOT}/src/vm/suspend.c")
        target_link_libraries(zyron_async_rescue_tests PRIVATE zyron_metaclasses ${ZYRON_TYPE_RUNTIME_LIBRARIES})
        set_target_properties(zyron_async_rescue_tests PROPERTIES
            C_STANDARD 17 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
        foreach(async_case async_cancel_rescue async_error_identity async_invalid_wait async_cycle async_unhandled async_ensure_rethrow async_ensure_replace async_boundary_internal async_oom_depth)
            add_test(NAME metaclasses.${async_case} COMMAND zyron_async_rescue_tests ${async_case})
        endforeach()
    endif()
    add_executable(zyron_umed_adapter_tests tests/test_umed_adapter.c
        tests/fixtures/mock_classes.c tests/fixtures/mock_runtime.c
        src/umed_adapter.c src/class_factory.c src/type_protocol.c src/diagnostic.c)
    target_include_directories(zyron_umed_adapter_tests PRIVATE include tests/fixtures)
    set_target_properties(zyron_umed_adapter_tests PROPERTIES
        C_STANDARD 17 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    foreach(umed_case umed_plain umed_hooks umed_rollback umed_foreign umed_metaclass_compatibility umed_status)
        add_test(NAME metaclasses.${umed_case} COMMAND zyron_umed_adapter_tests ${umed_case})
    endforeach()
    # Optional genuine class + heap integration. May point to a separate checkout.
    set(ZYRON_UMED_SOURCE_ROOT "" CACHE PATH "Checkout of Umed's feature/classes branch")
    if(ZYRON_REAL_UMED_API AND (ZYRON_UMED_RUNTIME_LIBRARIES OR ZYRON_UMED_SOURCE_ROOT))
        add_executable(zyron_umed_integration_tests tests/test_umed_adapter.c)
        target_compile_definitions(zyron_umed_integration_tests PRIVATE ZYRON_REAL_UMED_TEST=1)
        target_link_libraries(zyron_umed_integration_tests PRIVATE zyron_metaclasses)
        if(ZYRON_UMED_RUNTIME_LIBRARIES)
            target_link_libraries(zyron_umed_integration_tests PRIVATE ${ZYRON_UMED_RUNTIME_LIBRARIES})
        else()
            file(GLOB umed_memory_sources CONFIGURE_DEPENDS "${ZYRON_UMED_SOURCE_ROOT}/src/memory/*.c")
            target_sources(zyron_umed_integration_tests PRIVATE
                "${ZYRON_UMED_CLASS_INCLUDE_DIR}/classes.c" ${umed_memory_sources})
        endif()
        set_target_properties(zyron_umed_integration_tests PROPERTIES
            C_STANDARD 17 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
        add_test(NAME metaclasses.umed_real_integration COMMAND zyron_umed_integration_tests)
    endif()
    if(MSVC)
        target_compile_options(zyron_metaclasses PRIVATE /W4)
        target_compile_options(zyron_metaclasses_tests PRIVATE /W4)
        target_compile_options(zyron_fault_tests PRIVATE /W4)
        target_compile_options(zyron_type_adapter_tests PRIVATE /W4)
        target_compile_options(zyron_umed_adapter_tests PRIVATE /W4)
    elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(zyron_metaclasses PRIVATE -Wall -Wextra -Wpedantic)
        target_compile_options(zyron_metaclasses_tests PRIVATE -Wall -Wextra -Wpedantic)
        target_compile_options(zyron_fault_tests PRIVATE -Wall -Wextra -Wpedantic)
        target_compile_options(zyron_type_adapter_tests PRIVATE -Wall -Wextra -Wpedantic)
        target_compile_options(zyron_umed_adapter_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()
