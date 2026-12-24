# Owner: Zaynab (feature/iteration)
zy_add_library(zy_parser SOURCES prototypes/parser/pratt.c prototypes/parser/descent.c)
target_include_directories(zy_parser PUBLIC "${PROJECT_SOURCE_DIR}/prototypes/parser")

if(BUILD_TESTING)
    zy_add_test(parser.pratt SOURCES prototypes/parser/test_pratt.c LINK zy_parser)
    zy_add_test(parser.descent SOURCES prototypes/parser/test_descent.c LINK zy_parser)
endif()
