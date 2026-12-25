# Owner: Zaynab (feature/iteration)
if(NOT TARGET zy_lexer OR NOT TARGET zy_ast)
    zy_skip("parser" "needs the lexer and ast modules")
    return()
endif()
set(zy_parser_sources prototypes/parser/pratt.c prototypes/parser/descent.c)
zy_add_library(zy_parser SOURCES ${zy_parser_sources} LINK zy_lexer zy_ast)
target_include_directories(zy_parser PUBLIC "${PROJECT_SOURCE_DIR}/prototypes/parser")

if(BUILD_TESTING)
    # One program for both test files. It brings its own arena for the AST.
    zy_add_test(parser.syntax
        SOURCES prototypes/ast/ast.c ${zy_parser_sources}
                prototypes/parser/test_pratt.c prototypes/parser/test_descent.c
        INCLUDE prototypes/ast LINK zy_lexer)
    if(TARGET zy_semantic)
        zy_add_test(parser.semantics
            SOURCES prototypes/parser/test_parser_semantics.c LINK zy_parser zy_semantic)
        zy_add_test(functions.parser
            SOURCES tests/integration/test_parser_semantic.c LINK zy_parser zy_semantic)
    else()
        zy_skip("parser with semantic analyzer" "needs the functions module")
    endif()
endif()
