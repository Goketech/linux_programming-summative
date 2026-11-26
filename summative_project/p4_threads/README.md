# Project 4 - Multithreaded Library Book Reservation System

## Purpose
A producer/consumer simulation using POSIX threads. A **student** thread
(producer) submits 15 book reservations into a shared bounded queue of
capacity 5. A **library staff** thread (consumer) processes them, and a
**monitor** thread reports statistics every 4 seconds.

| Thread | Function | Timing | Behaviour |
|--------|----------|--------|-----------|
| Producer (student) | `producer()` | 1 s per submission | reservation IDs 1..15, book ID `(id*7+3)%20+1`; blocks while the queue is FULL |
| Consumer (staff) | `consumer()` | 3 s per reservation | even book ID → **APPROVED**, odd → **REJECTED**; blocks while the queue is EMPTY |
| Monitor | `monitor()` | every 4 s | prints submitted / processed / approved / rejected / queue size |

The 15 book IDs are 11, 18, 5, 12, 19, 6, 13, 20, 7, 14, 1, 8, 15, 2, 9.
Seven are even, so the deterministic final result is **15 submitted, 15
processed, 7 approved, 8 rejected**.

## Requirements
Linux, gcc and POSIX threads (glibc). Optional: `valgrind` (helgrind) and a
gcc that supports `-fsanitize=thread`.

## Files
| File | Description |
|------|-------------|
| `library.c` | the program |
| `Makefile` | `make`, `make tsan`, `make test`, `make evidence`, `make clean` |

## Compilation
```bash
gcc -Wall -Wextra -O2 -pthread -o library library.c     # or: make
make tsan                                               # ThreadSanitizer build: library_tsan
```

## Execution
```bash
./library            # real timings: about 47 seconds
./library --fast     # identical logic with every delay divided by 10 (about 5 s);
                     # the log still shows the *simulated* time
./library | tee run.txt
```
There is no input: the program takes no data, only the optional `--fast` flag.

## Expected output (excerpt; the full real run is in `evidence/p4_sample_output.txt`)
```
[t=+  1.0s][PRODUCER] submitted reservation #1  (book 11)   queue 1/5
[t=+  1.0s][STAFF   ] took reservation #1  (book 11)      queue 0/5
...
[t=+  8.0s][PRODUCER] submitted reservation #8  (book 20)   queue 5/5
[t=+  9.0s][PRODUCER] queue FULL (5/5) - student waiting to submit #9
[t=+ 10.0s][STAFF   ] reservation #3  (book  5) REJECTED   [processed 3/15]
[t=+ 10.0s][STAFF   ] took reservation #4  (book 12)      queue 4/5
[t=+ 10.0s][PRODUCER] space available (4/5) - student resumes
[t=+ 10.0s][PRODUCER] submitted reservation #9  (book  7)   queue 5/5
[t=+ 12.0s][MONITOR ] submitted=9  processed=3  approved=1  rejected=2  queue=5/5
...
[t=+ 46.0s][STAFF   ] reservation #15 (book  9) REJECTED   [processed 15/15]
[t=+ 46.0s][MONITOR ] FINAL  submitted=15 processed=15 approved=7  rejected=8  queue=0/5

===== Final Summary =====
Total submitted : 15
Total processed : 15
Approved        : 7
Rejected        : 8
Queue remaining : 0
Invariant check : PASS (approved + rejected == processed == submitted == 15, expected approved = 7)
Program terminated successfully
```
The exact millisecond interleaving differs slightly between runs; the final
numbers never change. The exit status is 0 when the invariant check passes.

## Design and synchronisation
**Shared data.** The circular buffer (`queue[5]`, `head`, `tail`, `count`)
and all counters and flags live in one `Library` struct. They are only ever
read or written while holding `lib.lock` (a `pthread_mutex_t`).

**Queue operations.** `queue_push` writes at `tail` and `queue_pop` reads at
`head`. Both advance the index with `(i + 1) % CAPACITY`, so the buffer
wraps around. The caller must hold the lock.

**Condition variables.**
* `not_full`: the producer waits on it while `count == CAPACITY`, and the
  consumer signals it after every `queue_pop`.
* `not_empty`: the consumer waits on it while `count == 0`, and the producer
  signals it after every `queue_push`.
* `finished`: broadcast once at the end. The monitor uses it with
  `pthread_cond_timedwait` (absolute `CLOCK_MONOTONIC` deadline) as an
  *interruptible* 4-second sleep.

`pthread_cond_wait` atomically unlocks the mutex while the thread sleeps and
re-locks it before returning. The wait is always inside a **`while` loop
that re-tests the condition**, never a plain `if`, because POSIX allows
spurious wake-ups and another thread may have changed the state before this
one re-acquires the lock.

**Lock placement.** The 1-second "fill in the form" sleep and the 3-second
processing sleep happen *outside* the lock. The critical sections are only a
few instructions long, so the threads never block each other while
"working".

**Monitor safety.** The monitor reads all five values while holding
`lib.lock`, so each report is a consistent snapshot. It never sees, for
example, `processed` updated without `approved`.

**Logging.** `log_msg()` prints one whole line under a separate `log_lock`,
prefixed with the elapsed `CLOCK_MONOTONIC` time and the thread role. The
lock order is always `lib.lock → log_lock`, never the reverse, so the two
mutexes cannot deadlock.

**Termination.** After the 15th submission the producer sets
`producer_done` and broadcasts `not_empty`. When the consumer finishes the
15th reservation it sets `all_done` *under the lock* and broadcasts **all**
condition variables, so no thread can remain blocked. The monitor wakes
immediately (it does not wait out its 4 s) and prints a final report.
`main` `pthread_join`s all three threads, checks the invariant, destroys the
mutexes and condition variables, and prints `Program terminated
successfully`.

**Error handling.** Every pthread call goes through `PT_CHECK`, which
prints the error (`strerror(rc)`) and exits if the call fails.

## Verification (`make evidence`)
* `evidence/p4_sample_output.txt`: full real-time run (1 s / 3 s / 4 s).
* `evidence/p4/repeat_run_{1,2,3}.txt`: three more runs. The invariant
  passes every time.
* `evidence/p4/tsan_run.txt`: ThreadSanitizer build, no data races reported.
* `evidence/p4/helgrind_run.txt`: valgrind helgrind result.

## Troubleshooting
* `undefined reference to pthread_create`: add `-pthread`.
* TSAN fails with `unexpected memory mapping` (Ubuntu 24.04 kernels): run
  `sudo sysctl vm.mmap_rnd_bits=28`.
