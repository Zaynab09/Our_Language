# Owner: Firuz (feature/collections, feature/literal-decoder)
set(zy_lexer_sources src/lexer/lexer.c)
set(zy_lexer_tests tests/lexer/test_lexer.c)
# The text and rune decoder; test_lexer.c calls its tests.
if(EXISTS "${PROJECT_SOURCE_DIR}/src/lexer/literal.c")
    list(APPEND zy_lexer_sources src/lexer/literal.c)
    list(APPEND zy_lexer_tests tests/lexer/test_literal.c)
endif()

zy_add_library(zy_lexer SOURCES ${zy_lexer_sources})

if(BUILD_TESTING)
    if(APPLE)
        zy_skip(lexer.unit "the linker has no --wrap")
    else()
        zy_add_test(lexer.unit
            SOURCES ${zy_lexer_sources} ${zy_lexer_tests} tests/support/alloc.c
            INCLUDE tests
            WRAP malloc calloc realloc free)
    endif()
endif()
