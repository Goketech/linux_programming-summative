# Presentation Script (target 7:45, about 1,050 words at ~135 wpm)

Each section lists **[SHOW]**, what is on screen, then the narration to read.
The commands are in `demo_commands.md`, and `run_demo.sh` runs them one
section at a time (press Enter to advance).

---

## 0:00 – 0:30 · Introduction (~70 words)
**[SHOW]** Terminal at `summative_project/`, run `tree -L 1` or show the top-level README.

> Hello, my name is [YOUR NAME], student ID [STUDENT ID]. This is my Linux
> Programming summative. I built five projects: reverse engineering an ELF
> binary, an assembly sensor validator, a Python C extension, a multithreaded
> library reservation system, and a concurrent TCP registration server.
> Everything is built with make, compiles with zero warnings, and has
> automated tests. Let me walk through each one.

## 0:30 – 2:15 · Project 1, ELF reverse engineering (~235 words)
**[SHOW]** `file program` → `readelf -h program` → `readelf -S -W program | grep -E "text|data|bss|plt|got"`

> Project one is a bank transaction program with exactly three functions
> plus main, global variables, a struct, and calloc and free. I compiled it
> and stripped it, so there are no symbols at all: nm says "no symbols".
>
> readelf tells me it is a 64-bit x86-64 ELF of type DYN, a
> position-independent executable, so the loader can place it at a random
> address. The entry point is 0x1140. The machine code is in .text, string
> literals in .rodata, my initialised globals like the opening balance in
> .data, and the zero-initialised counters in .bss, which takes no space in
> the file.

**[SHOW]** `objdump -d -M intel program | sed -n '/1140:/,/1165:/p'` then the `call 1229 / 131b / 15c9` lines in main.

> To find main without symbols, I start at the entry point. _start loads
> main's address into rdi with lea rdi 0x1723 and calls __libc_start_main.
> Inside main there are three calls, to 0x1229, 0x131b and 0x15c9. Those are
> my three functions, and I reconstructed each one from its prologue, stack
> slots and calls. For example, cmp al, 0x44 is the comparison with 'D' for
> deposit, and cmp, jl at the bottom is the loop back-edge.

**[SHOW]** `readelf -d program | grep -E "NEEDED|FLAGS"` and the `.plt.sec` stub for printf.

> It is dynamically linked against libc. Calls go through PLT stubs that
> jump through the GOT. This binary uses BIND_NOW, so the loader fills the
> GOT before main and the GOT is then made read-only.

**[SHOW]** `strace ./program 2>&1 | tail -8`

> strace shows execve, mmap of libc, mprotect, one brk to create the heap,
> the write calls from printf, and finally exit_group(0).

## 2:15 – 3:15 · Project 2, Assembly (~130 words)
**[SHOW]** `cat -A sensor_readings.txt` → `make && ./sensor` → `make test | tail -3`

> Project two is pure x86-64 assembly with no C library, using only raw
> syscalls: open, read, write, close and exit. It reads the file in 4
> kilobyte chunks and feeds every byte into a small state machine, so a
> record can be split across two reads. A reading is valid only if it is
> all digits and between 0 and 100. Here we get six records, four valid,
> sum 95, minimum 18 and maximum 30.
>
> The hard part was edge cases: Windows line endings, empty lines, a missing
> final newline, and numbers that would overflow 64 bits. I stop
> accumulating once the value passes 100. My test script runs 14 cases and
> compares each against a Python reference implementation. All pass.

## 3:15 – 4:45 · Project 3, Python C extension (~195 words)
**[SHOW]** `python3 setup.py build_ext --inplace` → `python3 test_sensor_processor.py | head -30`

> Project three is a Python module written in C using the Python C API. It
> has five functions: filter_readings, count_outliers, moving_average,
> maximum_difference and sensor_summary. They accept a list or a tuple.
> Anything else raises TypeError, and bad ranges or windows raise
> ValueError, as you can see here.
>
> The important part is reference counting. Items from a list are borrowed
> references, so I never decrement them. PyList_SET_ITEM steals a reference,
> but PyList_Append does not, so I decref after appending. Every error path
> frees the partial result. My leak check calls every function two hundred
> thousand times and the memory stays flat.
>
> moving_average uses a sliding window. Instead of re-adding w values, I add
> the new value and subtract the old one, which is O(n) instead of O(n times
> w). To stop floating-point drift I use compensated summation.

**[SHOW]** `python3 benchmark.py`

> On one million readings the C versions are between three and eleven times
> faster than the same algorithms in pure Python, and moving_average is
> thirty times faster than the naive version, because the loop runs as
> machine code on C doubles with no interpreter overhead per element.

## 4:45 – 6:15 · Project 4, Multithreading (~195 words)
**[SHOW]** `./library --fast` (or play the real-time run sped up). Pause on the "queue FULL" and "space available" lines.

> Project four is the producer-consumer problem with POSIX threads. A
> student thread submits fifteen reservations, one per second, into a
> circular buffer of size five. A staff thread takes three seconds to
> process each one: even book IDs are approved, odd ones rejected. A monitor
> thread prints statistics every four seconds.
>
> All shared data is protected by one mutex, and two condition variables
> coordinate the threads: not_full and not_empty. Because the producer is
> three times faster, the queue fills up. Here the producer logs "queue
> FULL" and waits, and when staff removes an item and signals not_full, it
> logs "space available" and continues.
>
> I always wait inside a while loop, because of spurious wake-ups. The
> sleeps happen outside the lock. For shutdown, the consumer sets a done
> flag and broadcasts every condition variable, so the monitor exits
> immediately instead of sleeping. Final result: fifteen submitted, fifteen
> processed, seven approved, eight rejected, and the invariant check passes.
> ThreadSanitizer reports no data races.

## 6:15 – 7:45 · Project 5, TCP registration (~195 words)
**[SHOW]** Terminal 1: `./server 8080 -r`. Terminal 2: `./client 127.0.0.1 8080`, log in as S1002, list, register for 101, quit.

> Project five is a TCP server for event registration, with a thread per
> client. The client authenticates with a student ID, sees the events with
> available seats, and registers. When I quit, it prints "Registration
> session closed, Goodbye, S1002".

**[SHOW]** `bash tests/demo.sh` summary, or `python3 tests/proto.py race 127.0.0.1 8080 101 12 5`

> The critical problem is the race condition on the last seats. The capacity
> check and the update happen inside one critical section, under one mutex,
> so there is no gap between checking and booking. My race test releases
> twelve clients through a barrier at the same instant for an event with
> five seats. Exactly five succeed and seven get "full", in twenty out of
> twenty runs. The last-seat test always has exactly one winner.
>
> I never hold a lock during network I/O, so a slow or crashed client cannot
> block anyone. Killing a client with kill -9 is logged and cleaned up. The
> server also has an idle timeout, persistent storage, and a graceful
> shutdown that prints the final registration table.

## 7:45 – 8:00 · Wrap-up (~35 words)
**[SHOW]** `make test` summary lines, or the report's compliance checklist.

> To sum up: five working projects, all tested, with evidence captured on
> real x86-64 Linux. Thank you for watching.

---
**Pacing tips:** record each project as a separate clip and join them. For
P4 use `--fast`, or speed up the 47-second real run 4×. Keep the terminal
font at 16 pt or larger.
