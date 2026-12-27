# Owner: Firuz (feature/collections, feature/literal-decoder)
set(zy_lexer_sources src/lexer/lexer.c src/lexer/literal.c)

zy_add_library(zy_lexer SOURCES ${zy_lexer_sources})

if(BUILD_TESTING)
    # Exercise the library used by Compiler even on linkers without --wrap.
    zy_add_test(lexer.literals SOURCES tests/lexer/test_literal.c
        INCLUDE tests DEFINE ZY_LITERAL_TEST_MAIN LINK zy_lexer)
    if(APPLE)
        zy_skip(lexer.unit "the linker has no --wrap")
    else()
        zy_add_test(lexer.unit
            SOURCES ${zy_lexer_sources} tests/lexer/test_lexer.c tests/lexer/test_literal.c
                    tests/support/alloc.c
            INCLUDE tests
            WRAP malloc calloc realloc free)
    endif()
endif()
