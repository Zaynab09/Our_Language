# Helpers shared by all modules. Paths are relative to the project root.
include_guard(GLOBAL)

add_library(zy_options INTERFACE)
# GCC gives false warnings together with ThreadSanitizer, so they stay warnings.
target_compile_options(zy_options INTERFACE
    -pedantic-errors -Wall -Wextra -Wconversion -Wshadow
    $<$<AND:$<BOOL:${ZYRON_WERROR}>,$<NOT:$<BOOL:${ZYRON_SANITIZE_THREAD}>>>:-Werror>)
target_include_directories(zy_options INTERFACE "${PROJECT_SOURCE_DIR}/include")
if(ZYRON_SANITIZE)
    set(zy_sanitize_flags -fsanitize=address,undefined
        -fno-omit-frame-pointer -fno-sanitize-recover=all)
    target_compile_options(zy_options INTERFACE ${zy_sanitize_flags})
    target_link_options(zy_options INTERFACE ${zy_sanitize_flags})
endif()

if(ZYRON_SANITIZE_THREAD)
    if(ZYRON_SANITIZE)
        message(FATAL_ERROR "ZYRON_SANITIZE and ZYRON_SANITIZE_THREAD cannot be combined")
    endif()
    target_compile_options(zy_options INTERFACE -fsanitize=thread -fno-omit-frame-pointer)
    target_link_options(zy_options INTERFACE -fsanitize=thread)
endif()

# zy_add_module(<name> IF_EXISTS <file>)
# Includes cmake/modules/<name>.cmake when <file> is present.
macro(zy_add_module name)
    cmake_parse_arguments(ZY_MODULE "" "IF_EXISTS" "" ${ARGN})
    if(EXISTS "${PROJECT_SOURCE_DIR}/${ZY_MODULE_IF_EXISTS}")
        include("${PROJECT_SOURCE_DIR}/cmake/modules/${name}.cmake")
        set_property(GLOBAL APPEND PROPERTY ZY_MODULES_FOUND ${name})
    else()
        set_property(GLOBAL APPEND PROPERTY ZY_MODULES_MISSING ${name})
    endif()
endmacro()

# zy_expect_module(<name>): a planned module without published code. Replace it
# with zy_add_module and a file in cmake/modules when the code arrives.
function(zy_expect_module name)
    set_property(GLOBAL APPEND PROPERTY ZY_MODULES_MISSING ${name})
endfunction()

# zy_add_library(<name> SOURCES <file>... [LINK <target>...])
function(zy_add_library name)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "" "SOURCES;LINK")
    list(TRANSFORM ARG_SOURCES PREPEND "${PROJECT_SOURCE_DIR}/")
    add_library(${name} STATIC ${ARG_SOURCES})
    target_link_libraries(${name} PUBLIC ${ARG_LINK} PRIVATE zy_options)
    target_include_directories(${name} PUBLIC "${PROJECT_SOURCE_DIR}/include")
endfunction()

# zy_add_test(<name> SOURCES <file>... [LINK <target>...] [INCLUDE <dir>...]
#             [DEFINE <macro>...] [WRAP <function>...] [ARGS <argument>...])
# Builds one program with its own main() and registers it in CTest.
# WRAP lets a test replace functions such as malloc through the GNU linker.
# The module sources then go to SOURCES, so that they get the same flags.
# A test with a missing source is skipped, so the other modules still build.
function(zy_add_test name)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "" "SOURCES;LINK;INCLUDE;DEFINE;WRAP;ARGS")
    string(REPLACE "." "_" target "test_${name}")
    list(TRANSFORM ARG_SOURCES PREPEND "${PROJECT_SOURCE_DIR}/")
    foreach(source IN LISTS ARG_SOURCES)
        if(NOT EXISTS "${source}")
            file(RELATIVE_PATH source "${PROJECT_SOURCE_DIR}" "${source}")
            zy_skip(${name} "${source} was not found")
            return()
        endif()
    endforeach()
    list(TRANSFORM ARG_INCLUDE PREPEND "${PROJECT_SOURCE_DIR}/")
    add_executable(${target} ${ARG_SOURCES})
    target_link_libraries(${target} PRIVATE zy_options ${ARG_LINK})
    target_include_directories(${target} PRIVATE ${ARG_INCLUDE})
    target_compile_definitions(${target} PRIVATE ${ARG_DEFINE})
    # Release defines NDEBUG, which would silently turn assert() checks off.
    target_compile_options(${target} PRIVATE -UNDEBUG)
    foreach(function IN LISTS ARG_WRAP)
        target_compile_options(${target} PRIVATE -fno-builtin-${function})
        target_link_options(${target} PRIVATE LINKER:--wrap=${function})
    endforeach()
    add_test(NAME ${name} COMMAND ${target} ${ARG_ARGS})
    set_tests_properties(${name} PROPERTIES TIMEOUT 60)
endfunction()

# zy_skip(<what> <reason>): records a part that cannot be built yet.
function(zy_skip what reason)
    set_property(GLOBAL APPEND PROPERTY ZY_SKIPPED "${what}: ${reason}")
endfunction()

# Prints every module. With ZYRON_REQUIRE_ALL a missing required module or a
# skipped part stops the configuration.
function(zy_report_modules)
    get_property(found GLOBAL PROPERTY ZY_MODULES_FOUND)
    get_property(missing GLOBAL PROPERTY ZY_MODULES_MISSING)
    get_property(skipped GLOBAL PROPERTY ZY_SKIPPED)
    set(problems "")
    list(LENGTH found count)
    message(STATUS "ZYRON modules connected: ${count}")
    foreach(name IN LISTS found)
        message(STATUS "  [x] ${name}")
    endforeach()
    list(LENGTH missing count)
    message(STATUS "ZYRON modules missing: ${count}")
    foreach(name IN LISTS missing)
        if(name IN_LIST ZYRON_REQUIRED_MODULES)
            message(STATUS "  [ ] ${name} (required)")
            list(APPEND problems "module ${name} is missing")
        else()
            message(STATUS "  [ ] ${name}")
        endif()
    endforeach()
    list(LENGTH skipped count)
    message(STATUS "ZYRON parts skipped: ${count}")
    foreach(line IN LISTS skipped)
        message(STATUS "  [-] ${line}")
        list(APPEND problems "skipped ${line}")
    endforeach()
    foreach(name IN LISTS ZYRON_REQUIRED_MODULES)
        if(NOT name IN_LIST found AND NOT name IN_LIST missing)
            list(APPEND problems "unknown module ${name} in ZYRON_REQUIRED_MODULES")
        endif()
    endforeach()
    if(ZYRON_REQUIRE_ALL AND problems)
        list(JOIN problems "\n  " problems)
        message(FATAL_ERROR "ZYRON_REQUIRE_ALL is ON, but:\n  ${problems}")
    endif()
endfunction()
