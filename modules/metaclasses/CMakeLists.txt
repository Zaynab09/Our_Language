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
    set(ZYRON_REAL_VALUE_API TRUE)
else()
    set(ZYRON_REAL_VALUE_API FALSE)
    message(STATUS "Shared Value API not present: adapter only built in standalone tests")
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
    if(MSVC)
        target_compile_options(zyron_metaclasses PRIVATE /W4)
        target_compile_options(zyron_metaclasses_tests PRIVATE /W4)
        target_compile_options(zyron_fault_tests PRIVATE /W4)
    elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(zyron_metaclasses PRIVATE -Wall -Wextra -Wpedantic)
        target_compile_options(zyron_metaclasses_tests PRIVATE -Wall -Wextra -Wpedantic)
        target_compile_options(zyron_fault_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()
