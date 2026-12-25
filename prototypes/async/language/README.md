# Async functions in ZYRON

From the fork root on Linux (Bash, Git, C17 compiler):

    bash prototypes/async/language/build.sh
    build/zyron-async run prototypes/async/language/example.zy
    bash prototypes/async/language/test.sh

Use SANITIZE=1 for ASan/UBSan and aggressive GC at build time.
The build fetches missing pinned team commits from Zaynab09/Our_Language.
It applies language.patch in a temporary source tree to avoid merging pending
team branches. The AST snapshot predates LIST, so the overlay omits that
semantic case. The regular CLI and CMake targets remain unchanged.

Calling async func queues a task on the existing FIFO loop. AWAIT saves the
next instruction and retains the entire call and operand stacks (including
locals and initialization flags) in a GC-traced task context. Module globals
are shared. Await is legal at module scope and in async functions. All
waiters receive the result or error. The loop drains outstanding jobs and
reports unobserved failures. ASYNC and AWAIT use experimental bytes 43 and
44 (hex). Use this build for both compile and exec.

Limits: 512 simultaneous child tasks. Finished task handles and results
stay rooted until module exit. No preemption, timers, async I/O, language
cancellation or ensure unwinding. The synchronous module loader is unchanged.
