# Owner: Nozim (feature/concurrency)
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)
zy_add_library(zy_concurrency SOURCES prototypes/concurrency/concurrency.c LINK Threads::Threads)
target_include_directories(zy_concurrency PUBLIC "${PROJECT_SOURCE_DIR}/prototypes/concurrency")

if(BUILD_TESTING)
    zy_add_test(concurrency.sync SOURCES prototypes/concurrency/test_sync.c LINK zy_concurrency)
    if(ZYRON_SANITIZE_THREAD)
        zy_add_test(concurrency.race_detected
            SOURCES prototypes/concurrency/test_race.c LINK zy_concurrency)
        set_tests_properties(concurrency.race_detected PROPERTIES
            PASS_REGULAR_EXPRESSION "ThreadSanitizer: data race")
    endif()
    if(TARGET zy_memory AND TARGET zy_async)
        zy_add_test(concurrency.isolation
            SOURCES prototypes/concurrency/test_isolation.c
            LINK zy_concurrency zy_memory zy_async)
    else()
        zy_skip(concurrency.isolation "needs the memory and async modules")
    endif()
endif()
