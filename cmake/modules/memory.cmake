# Owner: Ibrohim (feature/memory-gc)
file(GLOB zy_memory_sources CONFIGURE_DEPENDS
    RELATIVE "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/src/memory/*.c")
zy_add_library(zy_memory SOURCES ${zy_memory_sources})

if(BUILD_TESTING)
    file(GLOB zy_memory_tests CONFIGURE_DEPENDS
        RELATIVE "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/tests/memory/*.c")
    zy_add_test(memory.unit SOURCES ${zy_memory_tests} LINK zy_memory)
    # The same tests, but every malloc must be paired with a free.
    if(APPLE)
        zy_skip(memory.audit "the linker has no --wrap")
    else()
        zy_add_test(memory.audit
            SOURCES ${zy_memory_sources} ${zy_memory_tests}
            DEFINE ZY_TEST_AUDIT
            WRAP malloc free)
    endif()
endif()
