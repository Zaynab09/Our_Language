# Extra targets only for the temporary combined tree. The shared CMake
# snapshot predates the runtime iterators, CLI and execution test targets.
target_sources(zy_iteration PRIVATE src/runtime/iterator.c src/runtime/iterator_value.c
    src/runtime/generator.c)
target_link_libraries(zy_iteration PUBLIC zy_closure)
target_include_directories(test_iteration_unit PRIVATE src/runtime)
target_link_libraries(test_integration_collection_roots PRIVATE zy_iteration)
zy_add_test(iteration.stream SOURCES prototypes/iteration/test_stream.c LINK zy_iteration)
zy_add_test(iteration.values
    SOURCES prototypes/iteration/test_iterator_value.c prototypes/memory/collection_roots.c
    INCLUDE prototypes/memory LINK zy_iteration zy_classes)
zy_add_test(async.stress SOURCES prototypes/async/test_stress.c LINK zy_async_frame)

zy_add_module(execution IF_EXISTS src/vm/vm.c)
# Only the GC stress test needs the one-byte threshold in normal builds.
# Recompile vm.c for this target, leaving the shared VM's budget untouched.
zy_add_test(integration.vm_roots
    SOURCES tests/memory/integration/test_vm_roots.c src/vm/vm.c tests/support/alloc.c
    INCLUDE tests DEFINE ZY_EXEC_GC_BUDGET=1
    LINK zy_execution WRAP malloc calloc realloc free)
