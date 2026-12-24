# Owner: Firuz (feature/collections)
zy_add_library(zy_lexer SOURCES src/lexer/lexer.c)

if(BUILD_TESTING)
    if(APPLE)
        zy_skip(lexer.unit "the linker has no --wrap")
    else()
        zy_add_test(lexer.unit
            SOURCES src/lexer/lexer.c tests/lexer/test_lexer.c tests/support/alloc.c
            INCLUDE tests
            WRAP malloc calloc realloc free)
    endif()
endif()
