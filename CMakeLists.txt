# Common build of ZYRON. How to use and extend it: docs/BUILD.md
cmake_minimum_required(VERSION 3.21)
# The modules are tested with -O2; CMake would use -O3 for GCC and Clang.
set(CMAKE_C_FLAGS_RELEASE "-O2 -DNDEBUG" CACHE STRING "C flags for Release")
project(zyron VERSION 0.1.0 LANGUAGES C)

option(ZYRON_WERROR "Treat compiler warnings as errors" ON)
option(ZYRON_SANITIZE "Build with AddressSanitizer and UBSan" OFF)

if(NOT CMAKE_C_COMPILER_ID MATCHES "GNU|Clang" OR MSVC)
    message(FATAL_ERROR
        "ZYRON needs GCC or Clang, but CMake found '${CMAKE_C_COMPILER_ID}'. "
        "See docs/BUILD.md; delete the build directory before you retry.")
endif()

get_property(zy_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT zy_multi_config AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Debug or Release" FORCE)
endif()

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

include(CTest)
include(cmake/ZyronTargets.cmake)

# A module lives in its author's branch until it is merged into develop, so
# each one is added only when its files are present. The order matters: a
# module comes after the modules it uses.
zy_add_module(memory      IF_EXISTS src/memory/allocator.c)
zy_add_module(lexer       IF_EXISTS src/lexer/lexer.c)
zy_add_module(collections IF_EXISTS src/collections/sequence.c)
zy_add_module(value       IF_EXISTS src/runtime/value.c)
zy_add_module(ast         IF_EXISTS prototypes/ast/ast.c)
zy_add_module(classes     IF_EXISTS prototypes/classes/classes.c)
zy_add_module(functions   IF_EXISTS src/compiler/symtable.c)
zy_add_module(iteration   IF_EXISTS prototypes/iteration/iterator.c)
zy_add_module(parser      IF_EXISTS prototypes/parser/descent.c)
zy_add_module(async       IF_EXISTS prototypes/async/async.c)
zy_add_module(integration IF_EXISTS prototypes/memory/runtime_roots.c)

if(BUILD_TESTING)
    zy_add_test(build.toolchain SOURCES tests/build/test_toolchain.c)
endif()

zy_print_summary()
