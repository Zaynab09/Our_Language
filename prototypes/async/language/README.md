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
reports unobserved failures. Use this build for both compile and exec
(experimental opcodes 0x43 through 0x4a).

## Cancellation and cleanup

    async func echo():
        attempt:
            line = await read_async()
            when line != nil:
                await write_async(line)
        ensure:
            show("finished")

    t = echo()
    await t

cancel(t) requests cooperative cancellation of a ready or waiting task.
It returns false for repeated requests, running or finished tasks. A task
cancelled before it starts has no active cleanup blocks. Awaiting a cancelled
task raises TaskError after its cleanup finishes. Cancellation detaches the
waiter and cancels a pending I/O dependency if it has no remaining waiters.
Other child tasks continue independently.

Active ensure blocks run from inner to outer on fallthrough, give, stop,
skip, errors and cancellation. Cleanup can await. A new error during cleanup
replaces the previous failure. A cancellation arriving during an already
running cleanup can interrupt it at await. Control transfers out of cleanup
via give, stop or skip are rejected at runtime. No rescue syntax yet.

## Streams

read_async() returns a task for one stdin line, excluding LF. The last
unterminated line is delivered before nil at EOF. write_async(value) writes
the text representation to the output descriptor without adding LF and
returns a task for the byte count. Requests are FIFO per stream. On POSIX the loop
polls descriptors and handles partial transfers with O_NONBLOCK. Cancellation
cannot undo transferred bytes. Await writes before mixing them with show,
which remains synchronous. Cancel unused reads to allow the loop to drain.
Use pipes or terminals for readiness-based I/O. Regular files may still block.

Limits: 512 simultaneous child tasks. Finished task handles and results
stay rooted until module exit. No preemption or timers. The synchronous
module loader is unchanged.

## Windows x64

From an MSYS2 UCRT64 shell with Git, MinGW-w64 GCC, Bash and Python 3:

    CC=gcc bash prototypes/async/language/build.sh
    build/zyron-async.exe run prototypes/async/language/example.zy
    python prototypes/async/language/test_streams.py build/zyron-async.exe

Cross-compile on Linux with CC=x86_64-w64-mingw32-gcc. Use the Python
test on Windows. The Bash suite also needs Unix FIFO support.

Windows uses one worker per active stream for synchronous standard handles.
The event loop waits on thread handles and interrupts blocked transfers with
CancelSynchronousIo. Only the VM thread creates runtime values. Native
console I/O uses UTF-16 converted to/from UTF-8. Redirected streams use
raw UTF-8 bytes. Reading strips CRLF or LF and writing returns a UTF-8 byte
count. Use ordinary synchronous handles. Cancellation depends on driver
support. CLI paths still use the Windows narrow-character CRT.
