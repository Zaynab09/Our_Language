# Owner: Shohrux (feature/async)
zy_add_library(zy_async SOURCES prototypes/async/async.c)
target_include_directories(zy_async PUBLIC "${PROJECT_SOURCE_DIR}/prototypes/async")

if(BUILD_TESTING)
    zy_add_test(async.unit SOURCES prototypes/async/test_async.c LINK zy_async)
endif()
