# The pinned parser combines Pratt and descent in one executable. Its
# standalone tests provide their own arena. The VM uses the real one.
zy_add_library(zy_parser SOURCES prototypes/parser/pratt.c prototypes/parser/descent.c
    LINK zy_lexer zy_ast)
target_include_directories(zy_parser PUBLIC "${PROJECT_SOURCE_DIR}/prototypes/parser")
zy_add_test(parser.syntax
    SOURCES prototypes/ast/ast.c prototypes/parser/pratt.c prototypes/parser/descent.c
            prototypes/parser/test_pratt.c prototypes/parser/test_descent.c
    INCLUDE prototypes/ast LINK zy_lexer)
zy_add_test(parser.semantics SOURCES prototypes/parser/test_parser_semantics.c
    LINK zy_parser zy_semantic)
zy_add_test(functions.parser SOURCES tests/integration/test_parser_semantic.c
    LINK zy_parser zy_semantic)
