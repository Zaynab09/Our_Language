# Owner: Ziyodullo (feature/metaclasses)
# The module has its own CMakeLists.txt. Point it to the shared modules, so
# that it also builds the tests against the real runtime.
if(NOT TARGET zy_value OR NOT TARGET zy_classes OR NOT TARGET zy_async_frame)
    zy_skip("metaclasses" "need the value, classes, functions and async modules")
    return()
endif()
set(ZYRON_FUNCTIONS_SOURCE_ROOT "${PROJECT_SOURCE_DIR}")
set(ZYRON_ASYNC_SOURCE_ROOT "${PROJECT_SOURCE_DIR}")
# Share the dependency order between the adapter and its integration tests.
# Linking a static archive before its consumers can put it on the line twice.
add_library(zy_metaclass_runtime INTERFACE)
target_link_libraries(zy_metaclass_runtime INTERFACE zy_async_frame zy_classes zy_value)
set(ZYRON_TYPE_RUNTIME_LIBRARIES zy_metaclass_runtime)
set(ZYRON_UMED_RUNTIME_LIBRARIES zy_metaclass_runtime)
add_subdirectory("${PROJECT_SOURCE_DIR}/modules/metaclasses")

target_link_libraries(zyron_metaclasses PUBLIC zy_metaclass_runtime)

# Apply the common warnings and sanitizers, and keep assert() in the tests.
get_property(zy_metaclass_targets
    DIRECTORY "${PROJECT_SOURCE_DIR}/modules/metaclasses" PROPERTY BUILDSYSTEM_TARGETS)
foreach(target IN LISTS zy_metaclass_targets)
    get_target_property(type ${target} TYPE)
    if(type MATCHES "EXECUTABLE|_LIBRARY")
        target_link_libraries(${target} PRIVATE zy_options)
    endif()
    if(type STREQUAL "EXECUTABLE")
        target_compile_options(${target} PRIVATE -UNDEBUG)
    endif()
endforeach()

if(BUILD_TESTING)
    zy_add_test(async.fault
        SOURCES prototypes/async/test_async_fault.c LINK zyron_metaclasses)
endif()
