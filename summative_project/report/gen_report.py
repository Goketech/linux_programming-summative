#!/usr/bin/env python3
"""gen_report.py - assemble report/_build/report.md from the project READMEs,
analysis documents, full source files and captured evidence. The markdown is
then rendered to PDF/DOCX by pandoc (see build_report.sh)."""
import datetime
import glob
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DIR = os.path.join(ROOT, "report", "_build")
EV = os.path.join(ROOT, "evidence")

# Characters that LaTeX listings cannot typeset -> ASCII equivalents
ASCII_MAP = {
    "→": "->", "←": "<-", "↔": "<->", "≤": "<=", "≥": ">=", "×": "x", "−": "-",
    "–": "-", "—": "-", "…": "...", "·": "*", "Σ": "sum", "√": "sqrt", "±": "+/-",
    "“": '"', "”": '"', "‘": "'", "’": "'", "├": "|", "└": "`", "─": "-", "│": "|",
    "≈": "~", "µ": "u", "✓": "OK", "✗": "X",
}
CTRL = re.compile(r"[\x00-\x08\x0b-\x1f\x7f]")
ANSI = re.compile(r"\x1b\[[0-9;?]*[A-Za-z]")


def ascii_code(text):
    text = ANSI.sub("", text).replace("\r\n", "\n").replace("\r", "")
    text = text.expandtabs(8)
    for k, v in ASCII_MAP.items():
        text = text.replace(k, v)
    text = CTRL.sub("", text)
    return text.encode("ascii", "replace").decode().replace("?", "?")


def read(path):
    with open(os.path.join(ROOT, path), encoding="utf-8", errors="replace") as f:
        return f.read()


def code_block(text, lang="", numbered=False):
    text = ascii_code(text).rstrip("\n")
    fence = "~~~~~~~~"
    classes = []
    if lang:
        classes.append("." + lang)
    if numbered:
        classes.append(".numberLines")
    attr = "{" + " ".join(classes) + "}" if classes else ""
    return f"\n{fence}{attr}\n{text}\n{fence}\n"


def source(path, lang=""):
    full = os.path.join(ROOT, path)
    n = sum(1 for _ in open(full, encoding="utf-8", errors="replace"))
    return f"\n**`{path}`** ({n} lines)\n" + code_block(read(path), lang, numbered=True)


def evidence(path, title=None, max_lines=None, grep=None, head_note=True):
    """Embed a captured log (relative to evidence/)."""
    full = os.path.join(EV, path)
    if not os.path.exists(full):
        return f"\n*(evidence file `evidence/{path}` not present - run `make evidence`)*\n"
    lines = open(full, encoding="utf-8", errors="replace").read().splitlines()
    if grep:
        lines = [ln for ln in lines if re.search(grep, ln)]
    note = ""
    if max_lines and len(lines) > max_lines:
        note = f"\n*(first {max_lines} of {len(lines)} lines shown - full log: `evidence/{path}`)*\n"
        lines = lines[:max_lines]
    head = f"\n**Evidence: `evidence/{path}`**" + (f" - {title}" if title else "") + "\n" if head_note else ""
    return head + code_block("\n".join(lines)) + note


def shift_headings(md, by=1, strip_first=True):
    """Demote markdown headings (outside code fences) so a README fits
    under a chapter heading; optionally drop its top-level title."""
    out, in_code, dropped = [], False, False
    for line in md.splitlines():
        if re.match(r"^(```|~~~)", line):
            in_code = not in_code
            out.append(line)
            continue
        m = re.match(r"^(#{1,6}) (.*)$", line)
        if m and not in_code:
            if strip_first and not dropped and len(m.group(1)) == 1:
                dropped = True
                continue
            out.append("#" * min(6, len(m.group(1)) + by) + " " + m.group(2))
        else:
            out.append(line)
    return "\n".join(out)


def sanitize_md_code(md):
    """Convert ``` fences (also indented ones inside list items) to ~~~
    fences and apply the ASCII mapping to their contents."""
    pat = re.compile(r"^([ \t]*)```[^\n]*\n(.*?)^\1```[ \t]*$", re.S | re.M)

    def conv(m):
        ind, body = m.group(1), m.group(2)
        return f"\n{ind}~~~~~~~~\n{ascii_code(body).rstrip(chr(10))}\n{ind}~~~~~~~~\n"
    return pat.sub(conv, md)


def readme(path):
    return sanitize_md_code(shift_headings(read(path), by=1))


def screenshots(prefix):
    imgs = sorted(glob.glob(os.path.join(EV, "screenshots", prefix + "*.png")) +
                  glob.glob(os.path.join(EV, "screenshots", prefix + "*.jpg")))
    if not imgs:
        return ""
    s = "\n### Screenshots\n"
    for img in imgs:
        rel = os.path.relpath(img, OUT_DIR)
        s += f"\n![{os.path.basename(img)}]({rel}){{width=95%}}\n"
    return s


# ----------------------------------------------------------------------------
today = datetime.date.today().strftime("%d %B %Y")
md = []
md.append(f"""---
title: "Linux Programming - Summative Project Report"
subtitle: "Five Linux systems-programming projects: ELF analysis, x86-64 assembly, Python C extension, POSIX threads, TCP server"
author: "[YOUR NAME] - Student ID: [STUDENT ID]"
date: "African Leadership University - 2026 September Term - {today}"
toc: true
toc-depth: 2
numbersections: true
documentclass: report
classoption: [a4paper, 10pt, oneside]
geometry: [margin=2cm]
colorlinks: true
linkcolor: "blue!50!black"
urlcolor: "blue!50!black"
---
""")

md.append(r"""
# Overview

This report is the single submission document for the Linux Programming
summative. For each of the five projects it contains: an overview and the
design, the **complete README** (compilation, execution, inputs and expected
outputs), the **full source code**, the **captured test evidence**, and the
explanations each task asks for.

**Where the evidence comes from.** Every output in this report was produced
by commands that actually ran. Nothing was typed by hand. All evidence was
captured with `make evidence` on a **native x86-64 Ubuntu 24.04 machine**
(see the Appendix for the kernel, CPU and tool versions). The source tree
was developed on an Apple Silicon Mac and tested in an x86-64 Docker
container. Under that emulation `ptrace` (which `strace` and `gdb` need) is
unavailable, so the final evidence was captured on real x86-64 hardware
instead.

## How to build and run everything

~~~~~~~~{.bash}
# dependencies (Ubuntu/Debian)
sudo apt install build-essential nasm gdb strace ltrace valgrind python3-dev python3-setuptools

cd summative_project
make all        # build all five projects (zero warnings with -Wall -Wextra)
make test       # run every test suite
make evidence   # regenerate all logs in evidence/  (~4 minutes)
make report     # rebuild this PDF/DOCX
~~~~~~~~

| Project | Build | Run | Test |
|---------|-------|-----|------|
| P1 ELF | `make -C p1_elf` | `./program` | `make -C p1_elf evidence` |
| P2 Assembly | `nasm -f elf64 sensor.asm -o sensor.o && ld -o sensor sensor.o` | `./sensor` | `bash tests/run_tests.sh` |
| P3 C extension | `python3 setup.py build_ext --inplace` | `python3 test_sensor_processor.py` | same, plus `benchmark.py`, `leak_check.py` |
| P4 Threads | `gcc -Wall -Wextra -O2 -pthread -o library library.c` | `./library` (`--fast`) | `make tsan evidence` |
| P5 TCP | `make -C p5_tcp` | `./server 8080` + `./client 127.0.0.1 8080` | `bash tests/demo.sh` |

## Results at a glance

| Project | Result (from the evidence files) |
|---------|----------------------------------|
| P1 | stripped PIE analysed: `main` and the 3 functions reconstructed and cross-checked; 35 syscalls / 19 kinds classified; gdb session reproducible; valgrind: no leaks |
| P2 | 14/14 tests pass (CRLF, empty lines, empty file, overflow, >4 KB file, missing file, read error), every case cross-checked against a Python reference |
| P3 | 24/24 unit tests pass (also under `PYTHONMALLOC=debug`), leak check passes (RSS flat over 200k calls), 2.8×–10.7× faster than pure Python |
| P4 | 15 submitted / 15 processed / 7 approved / 8 rejected; FULL-wait visible; invariant PASS on 4 runs; ThreadSanitizer and helgrind: 0 errors |
| P5 | 18/18 scenario checks; race test 20/20 (exactly 5 of 12 win), last-seat 20/20 (exactly 1 of 2 wins); ThreadSanitizer: no data races |
""")

md.append(r"""
# Rubric Compliance Checklist

| Requirement | Where satisfied |
|-------------|-----------------|
| **P1** exactly three user functions + `main`, globals, struct, malloc/calloc + free, loop, if/else | `p1_elf/program.c`; Section 3.2 |
| P1 compiled as specified; stripped and debug builds | Makefile; `file`/`nm` output in 3.3 (A) |
| P1 ELF header, architecture, PIE type, entry point | 3.3 B1 |
| P1 `.text/.data/.bss/.plt/.got/.rodata` explained and tied to the program | 3.3 B2 |
| P1 static vs dynamic linking with evidence | 3.3 B3 |
| P1 `main` and functions identified in the **stripped** binary and reconstructed | 3.3 B4 (+ cross-check B4.6) |
| P1 one conditional branch and one loop explained, SSE instructions | 3.3 B5 |
| P1 PLT/GOT/dynamic loader, lazy binding vs BIND_NOW | 3.3 B6 |
| P1 strace: ≥5 syscalls, classification, malloc↔brk, printf↔write, exit_group | 3.3 C1–C5 |
| P1 gdb: breakpoints (_start, main, user function), backtrace, global/heap/stack inspection, memory explanation | 3.3 D1–D4, `commands.gdb` |
| P1 end-to-end execution narrative (ELF loading → termination) | 3.3 E |
| **P2** open/read/close/exit syscalls, error handling | `sensor.asm` (`_start`, `.open_failed`, `.read_failed`), tests 12–13 |
| P2 record extraction, numeric conversion, validation 0–100, stats, N/A | `parse_char`, `finish_record`, `print_report`; README table |
| P2 comments on all required topics; `.data`/`.bss`; call/ret subroutines | `sensor.asm` |
| P2 tests: spec example, CRLF, empty lines, empty file, invalid, overflow, big file, missing file | `tests/run_tests.sh`, Section 4.4 |
| **P3** five functions matching the spec examples, list **and** tuple | `sensor_processor.c`; demo output 5.4 |
| P3 argument validation and exceptions (≥2 invalid inputs, empty input) | README error table; tests `InvalidInput`, `test_empty` |
| P3 reference counting / memory management, no leaks | code comments; `leak_check.py` output |
| P3 formulas, complexity, numerical accuracy, performance discussion with real benchmark | README "Implementation notes" and "Performance"; `benchmark.py` output |
| **P4** capacity 5, 15 reservations, 1 s / 3 s / 4 s, mutex + 2 condvars | `library.c` constants and `Library` struct |
| P4 full/empty waits visible, monitor output, graceful termination, cleanup | `evidence/p4_sample_output.txt` (Section 6.4) |
| P4 comments explaining synchronisation; TSAN/helgrind clean | `library.c` header comment; TSAN and helgrind logs |
| **P5** thread-per-client server, ≥5 concurrent clients | `server.c` accept loop; scenario 7 (12 clients) |
| P5 authentication, event list, registration, duplicate/full/unknown handled | scenarios 1–6 |
| P5 atomic capacity check (no TOCTOU), race test, last seat | `register_student()`; race_test logs |
| P5 unexpected disconnect handling | scenario 9 (`kill -9`, silent connect) |
| P5 client goodbye message `Registration session closed. Goodbye, STUDENT_ID.` | `client.c` `quit_session()`; every scenario log |
| P5 extras: logging, idle timeout, graceful shutdown, persistence, MYEVENTS | README "Extras"; scenario logs |
| **All** comprehensive README per project | Sections 3.1, 4.1, 5.1, 6.1, 7.1 |
| Presentation recording (≤ 8 min, all projects) | `presentation/` (script, demo commands); recording submitted separately |
""")

# ---------------------------------------------------------------- P1
md.append("\n# Project 1 - ELF Executable Analysis (6 pts)\n")
md.append("\n## README\n" + readme("p1_elf/README.md"))
md.append("\n## Source code\n" + source("p1_elf/program.c", "c") + source("p1_elf/commands.gdb")
          + source("p1_elf/analyze.sh", "bash") + source("p1_elf/Makefile"))
md.append("\n## Analysis report (Parts B, C, D)\n" + sanitize_md_code(shift_headings(read("p1_elf/P1_analysis_report.md"), by=1)))
md.append("\n## Additional raw evidence\n")
md.append(evidence("p1/A_build_info.txt", "build artefacts and program output"))
md.append(evidence("p1/A_valgrind.txt", "memory check", grep=r"HEAP SUMMARY|in use at exit|total heap|freed|ERROR SUMMARY|^\$"))
md.append(evidence("p1/B2_readelf_S.txt", "complete section table"))
md.append(evidence("p1/B3_readelf_l.txt", "program headers and section-to-segment mapping"))
md.append(evidence("p1/C3_strace_c.txt", "syscall summary"))
md.append(evidence("p1/C2_strace_pipe_raw.txt", "complete strace with stdout redirected to a pipe"))
md.append(evidence("p1/D_gdb_output.txt", "complete GDB session", max_lines=400))
md.append(screenshots("p1"))

# ---------------------------------------------------------------- P2
md.append("\n# Project 2 - x86-64 Assembly Sensor Validation (2 pts)\n")
md.append("\n## README\n" + readme("p2_asm/README.md"))
md.append("\n## Source code\n" + source("p2_asm/sensor.asm") + source("p2_asm/Makefile")
          + source("p2_asm/tests/run_tests.sh", "bash") + source("p2_asm/tests/reference.py", "python")
          + source("p2_asm/tests/evidence.sh", "bash"))
md.append("\n## Execution evidence\n")
md.append(evidence("p2_execution.txt", "terminal transcript: valid, invalid, empty records, empty file, missing file"))
md.append(evidence("p2/test_results.txt", "automated test suite"))
md.append(evidence("p2/build_info.txt", "toolchain versions and binary properties"))
md.append(evidence("p2/strace.txt", "the raw syscalls made by the assembly program (no libc)"))
md.append(screenshots("p2"))

# ---------------------------------------------------------------- P3
md.append("\n# Project 3 - Python C Extension `sensor_processor` (5 pts)\n")
md.append("\n## README (includes design, complexity and performance discussion)\n" + readme("p3_pyext/README.md"))
md.append("\n## Source code\n" + source("p3_pyext/sensor_processor.c", "c") + source("p3_pyext/setup.py", "python")
          + source("p3_pyext/test_sensor_processor.py", "python") + source("p3_pyext/benchmark.py", "python")
          + source("p3_pyext/leak_check.py", "python") + source("p3_pyext/Makefile"))
md.append("\n## Test evidence\n")
md.append(evidence("p3/build_log.txt", "build (setuptools, -O2 -Wall -Wextra, no warnings)"))
md.append(evidence("p3/test_output.txt", "demonstration and unit tests"))
md.append(evidence("p3/test_pymalloc_debug.txt", "same tests under PYTHONMALLOC=debug -X dev", grep=r"ALL TESTS|FAILED|Error|exit="))
md.append(evidence("p3/leak_check.txt", "reference-leak check"))
md.append(evidence("p3/benchmark.txt", "C vs pure Python, 1,000,000 floats"))
md.append(screenshots("p3"))

# ---------------------------------------------------------------- P4
md.append("\n# Project 4 - Multithreaded Library Reservation System (6 pts)\n")
md.append("\n## README (includes the synchronisation design)\n" + readme("p4_threads/README.md"))
md.append("\n## Source code\n" + source("p4_threads/library.c", "c") + source("p4_threads/Makefile"))
md.append("\n## Execution evidence\n")
md.append(evidence("p4_sample_output.txt", "complete real-time run (1 s / 3 s / 4 s timings)"))
md.append(evidence("p4/repeat_runs_summary.txt", "three repeated runs - invariants always hold"))
md.append(evidence("p4/tsan_run.txt", "ThreadSanitizer build", grep=r"Invariant|terminated|tsan exit|ThreadSanitizer"))
md.append(evidence("p4/helgrind_run.txt", "valgrind --tool=helgrind", grep=r"ERROR SUMMARY|Possible data race|Invariant|terminated|Command"))
md.append(screenshots("p4"))

# ---------------------------------------------------------------- P5
md.append("\n# Project 5 - Concurrent TCP Event Registration (6 pts)\n")
md.append("\n## README (includes protocol, concurrency and design explanation)\n" + readme("p5_tcp/README.md"))
md.append("\n## Source code\n" + source("p5_tcp/common.h", "c") + source("p5_tcp/server.c", "c")
          + source("p5_tcp/client.c", "c") + source("p5_tcp/students.txt") + source("p5_tcp/Makefile")
          + source("p5_tcp/tests/demo.sh", "bash") + source("p5_tcp/tests/proto.py", "python"))
md.append("\n## Demonstration evidence\n")
md.append(evidence("p5/scenarios.txt", "all scenarios with headings (client side)"))
md.append(evidence("p5/server_log_scenarios.txt", "server log for the scenarios (timestamps, active clients, disconnects, shutdown)"))
md.append(evidence("p5/server_log_persistence.txt", "restart: registrations restored from disk"))
md.append(evidence("p5/server_log_idle.txt", "idle timeout"))
md.append(evidence("p5/race_test.txt", "race test (12 clients, 5 seats) and last-seat test, 20 iterations each"))
md.append(evidence("p5/race_test_tsan.txt", "the same tests against the ThreadSanitizer server build"))
md.append(evidence("p5/race_test_server.txt", "server log of race iteration 1", max_lines=60))
md.append(screenshots("p5"))

# ---------------------------------------------------------------- Presentation + appendix
md.append("\n# Presentation\n")
md.append("""
The recording (≤ 8 minutes, covering all five projects) is submitted
separately. The narration script, the on-screen command list and a slide
outline are in `presentation/`. The script is reproduced here.
""")
md.append(sanitize_md_code(shift_headings(read("presentation/presentation_script.md"), by=1)))

md.append("\n# Appendix\n\n## A. Environment used for the evidence\n")
md.append(evidence("environment.txt", head_note=False))
md.append("\n## B. Clean build log (CI)\n" + evidence("build_log.txt", head_note=False, max_lines=80))
md.append("\n## C. File manifest\n")
manifest = []
for dirpath, dirnames, filenames in os.walk(ROOT):
    dirnames[:] = sorted(d for d in dirnames if d not in ("build", "__pycache__", "_build", ".git") and not d.endswith(".egg-info"))
    for fn in sorted(filenames):
        p = os.path.relpath(os.path.join(dirpath, fn), ROOT)
        if p.endswith((".o", ".so", ".zip", ".pdf", ".docx")) or p.startswith("evidence/"):
            continue
        manifest.append(f"{p:60s} {os.path.getsize(os.path.join(dirpath, fn)):>8d} bytes")
md.append(code_block("\n".join(manifest)))
md.append("\nEvidence files: " + ", ".join(sorted(os.path.relpath(p, ROOT) for p in glob.glob(os.path.join(EV, "**", "*.txt"), recursive=True))) + "\n")

def sanitize_inline(doc):
    """ASCII-map inline `code` spans (may wrap lines) outside fenced blocks;
    \\lstinline can only typeset ASCII."""
    parts = re.split(r"(^[ \t]*~~~~~~~~[^\n]*\n.*?^[ \t]*~~~~~~~~$)", doc, flags=re.S | re.M)
    res = []
    for p in parts:
        if p.lstrip(" \t").startswith("~~~~~~~~"):
            res.append(p)
        else:
            p = re.sub(r"`[^`]+`", lambda m: ascii_code(m.group(0)), p)
            # glyphs missing from Latin Modern -> TeX math (also fine in DOCX)
            p = p.replace("≤", "<=").replace("≥", ">=").replace("↔", "<->")
            res.append(p)
    return "".join(res)


os.makedirs(OUT_DIR, exist_ok=True)
with open(os.path.join(OUT_DIR, "report.md"), "w", encoding="utf-8") as f:
    f.write(sanitize_inline("\n".join(md)))
print("wrote", os.path.join(OUT_DIR, "report.md"))
