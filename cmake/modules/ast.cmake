# Owner: Umedjon (feature/classes)
if(TARGET zy_memory)
    zy_add_library(zy_ast SOURCES prototypes/ast/ast.c LINK zy_memory)
    target_compile_definitions(zy_ast PUBLIC ZY_AST_WITH_MEMORY)
    target_include_directories(zy_ast PUBLIC "${PROJECT_SOURCE_DIR}/prototypes/ast")
else()
    zy_skip(zy_ast "needs the memory module")
endif()

if(BUILD_TESTING)
    # Without ZY_AST_WITH_MEMORY the test brings its own arena.
    zy_add_test(ast.standalone
        SOURCES prototypes/ast/ast.c prototypes/ast/test_ast.c)
    if(TARGET zy_ast)
        zy_add_test(ast.memory SOURCES prototypes/ast/test_ast.c LINK zy_ast)
    endif()
    # Checks that AST and lexer use the same ZySourceSpan.
    if(TARGET zy_lexer)
        zy_add_test(ast.lexer
            SOURCES prototypes/ast/ast.c prototypes/ast/test_ast.c
            LINK zy_lexer
            DEFINE ZY_AST_WITH_LEXER)
    endif()
endif()
