# Owner: Zaynab (feature/iteration)
if(NOT TARGET zy_closure)
    zy_skip("iterators and generators" "need the functions and value modules")
    return()
endif()
file(GLOB zy_iteration_sources CONFIGURE_DEPENDS
    RELATIVE "${PROJECT_SOURCE_DIR}"
    "${PROJECT_SOURCE_DIR}/src/runtime/iterator*.c"
    "${PROJECT_SOURCE_DIR}/src/runtime/generator.c")
zy_add_library(zy_iteration SOURCES ${zy_iteration_sources} LINK zy_closure)

if(BUILD_TESTING)
    zy_add_test(iteration.unit
        SOURCES prototypes/iteration/test_iterator.c
        INCLUDE src/runtime LINK zy_iteration)
    zy_add_test(iteration.stream
        SOURCES prototypes/iteration/test_stream.c LINK zy_iteration)
    # The state machine prototype, independent of the runtime generator.
    zy_add_test(iteration.generator
        SOURCES prototypes/iteration/generator.c prototypes/iteration/test_generator.c)
    if(TARGET zy_classes)
        zy_add_test(iteration.values
            SOURCES prototypes/iteration/test_iterator_value.c prototypes/memory/collection_roots.c
            INCLUDE prototypes/memory LINK zy_iteration zy_classes)
    else()
        zy_skip(iteration.values "needs the classes module")
    endif()
endif()
