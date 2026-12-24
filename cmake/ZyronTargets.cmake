# Helpers shared by all modules. Paths are relative to the project root.
include_guard(GLOBAL)

add_library(zy_options INTERFACE)
target_compile_options(zy_options INTERFACE
    -pedantic-errors -Wall -Wextra -Wconversion -Wshadow
    $<$<BOOL:${ZYRON_WERROR}>:-Werror>)
target_include_directories(zy_options INTERFACE "${PROJECT_SOURCE_DIR}/include")
if(ZYRON_SANITIZE)
    set(zy_sanitize_flags -fsanitize=address,undefined
        -fno-omit-frame-pointer -fno-sanitize-recover=all)
    target_compile_options(zy_options INTERFACE ${zy_sanitize_flags})
    target_link_options(zy_options INTERFACE ${zy_sanitize_flags})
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

# zy_add_library(<name> SOURCES <file>... [LINK <target>...])
function(zy_add_library name)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "" "SOURCES;LINK")
    list(TRANSFORM ARG_SOURCES PREPEND "${PROJECT_SOURCE_DIR}/")
    add_library(${name} STATIC ${ARG_SOURCES})
    target_link_libraries(${name} PUBLIC ${ARG_LINK} PRIVATE zy_options)
    target_include_directories(${name} PUBLIC "${PROJECT_SOURCE_DIR}/include")
endfunction()

# zy_add_test(<name> SOURCES <file>... [LINK <target>...] [INCLUDE <dir>...]
#             [DEFINE <macro>...] [WRAP <function>...])
# Builds one program with its own main() and registers it in CTest.
# WRAP lets a test replace functions such as malloc through the GNU linker.
# The module sources then go to SOURCES, so that they get the same flags.
function(zy_add_test name)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "" "SOURCES;LINK;INCLUDE;DEFINE;WRAP")
    string(REPLACE "." "_" target "test_${name}")
    list(TRANSFORM ARG_SOURCES PREPEND "${PROJECT_SOURCE_DIR}/")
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
    add_test(NAME ${name} COMMAND ${target})
    set_tests_properties(${name} PROPERTIES TIMEOUT 60)
endfunction()

# zy_skip(<what> <reason>): records a part that cannot be built yet.
function(zy_skip what reason)
    set_property(GLOBAL APPEND PROPERTY ZY_SKIPPED "${what}: ${reason}")
endfunction()

function(zy_print_summary)
    get_property(found GLOBAL PROPERTY ZY_MODULES_FOUND)
    get_property(missing GLOBAL PROPERTY ZY_MODULES_MISSING)
    get_property(skipped GLOBAL PROPERTY ZY_SKIPPED)
    list(JOIN found ", " found)
    list(JOIN missing ", " missing)
    message(STATUS "ZYRON modules found: ${found}")
    message(STATUS "ZYRON modules not in this branch: ${missing}")
    foreach(line IN LISTS skipped)
        message(STATUS "ZYRON skipped ${line}")
    endforeach()
endfunction()
