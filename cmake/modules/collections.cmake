# Owner: Firuz (feature/collections)
file(GLOB zy_collections_sources CONFIGURE_DEPENDS
    RELATIVE "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/src/collections/*.c")
zy_add_library(zy_collections SOURCES ${zy_collections_sources})

if(BUILD_TESTING)
    if(APPLE)
        zy_skip(collections.unit "the linker has no --wrap")
    else()
        file(GLOB zy_collections_tests CONFIGURE_DEPENDS
            RELATIVE "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/tests/collections/*.c")
        zy_add_test(collections.unit
            SOURCES ${zy_collections_sources} ${zy_collections_tests} tests/support/alloc.c
            INCLUDE tests
            WRAP malloc calloc realloc free)
    endif()
endif()
