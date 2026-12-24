# Owner: Zaynab (feature/iteration)
file(GLOB zy_iteration_sources CONFIGURE_DEPENDS
    RELATIVE "${PROJECT_SOURCE_DIR}"
    "${PROJECT_SOURCE_DIR}/prototypes/iteration/iterator.c"
    "${PROJECT_SOURCE_DIR}/prototypes/iteration/generator.c")
zy_add_library(zy_iteration SOURCES ${zy_iteration_sources})
target_include_directories(zy_iteration PUBLIC "${PROJECT_SOURCE_DIR}/prototypes/iteration")

if(BUILD_TESTING)
    zy_add_test(iteration.unit
        SOURCES prototypes/iteration/test_iterator.c LINK zy_iteration)
    if(EXISTS "${PROJECT_SOURCE_DIR}/prototypes/iteration/generator.c")
        zy_add_test(iteration.generator
            SOURCES prototypes/iteration/test_generator.c LINK zy_iteration)
    endif()
endif()
