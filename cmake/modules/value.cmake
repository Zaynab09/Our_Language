# Owner: Yahyo (feature/value-object)
if(TARGET zy_memory AND TARGET zy_collections)
    set(zy_value_sources
        src/runtime/collection.c src/runtime/conversion.c src/runtime/number.c
        src/runtime/operations.c src/runtime/show.c src/runtime/text.c
        src/runtime/type.c src/runtime/value.c)
    zy_add_library(zy_value SOURCES ${zy_value_sources} LINK zy_memory zy_collections m)
    if(BUILD_TESTING)
        file(GLOB zy_value_tests CONFIGURE_DEPENDS
            RELATIVE "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/tests/value/*.c")
        zy_add_test(value.unit SOURCES ${zy_value_tests} LINK zy_value)
    endif()
else()
    zy_skip("values" "need the memory and collections modules")
endif()
