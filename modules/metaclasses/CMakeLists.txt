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

include(CTest)
if(BUILD_TESTING)
    add_executable(zyron_metaclasses_tests tests/test_metaclasses.c)
    target_link_libraries(zyron_metaclasses_tests PRIVATE zyron_metaclasses)
    set_target_properties(zyron_metaclasses_tests PROPERTIES
        C_STANDARD 17 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    foreach(case diagnostic diagnostic_boundaries types type_boundaries factory factory_boundaries)
        add_test(NAME metaclasses.${case} COMMAND zyron_metaclasses_tests ${case})
    endforeach()
    if(MSVC)
        target_compile_options(zyron_metaclasses PRIVATE /W4)
        target_compile_options(zyron_metaclasses_tests PRIVATE /W4)
    elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(zyron_metaclasses PRIVATE -Wall -Wextra -Wpedantic)
        target_compile_options(zyron_metaclasses_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()
