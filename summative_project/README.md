# Linux Programming - Summative Project (2026 September Term)

Five Linux systems-programming projects, each with its own detailed README,
Makefile, tests and captured evidence.

| # | Project | Folder | Points | Key topics |
|---|---------|--------|--------|------------|
| 1 | Investigating and reverse engineering an ELF executable | [`p1_elf/`](p1_elf/README.md) | 6 | ELF sections and segments, PIE, PLT/GOT, stripped-binary reconstruction, strace, gdb |
| 2 | x86-64 assembly sensor data validation | [`p2_asm/`](p2_asm/README.md) | 2 | NASM, raw syscalls, state machine, integer↔ASCII |
| 3 | Python C extension `sensor_processor` | [`p3_pyext/`](p3_pyext/README.md) | 5 | CPython C API, reference counting, O(n) algorithms, benchmarking |
| 4 | Multithreaded library reservation system | [`p4_threads/`](p4_threads/README.md) | 6 | pthreads, mutex, condition variables, bounded buffer |
| 5 | Concurrent TCP event registration | [`p5_tcp/`](p5_tcp/README.md) | 6 | sockets, thread-per-client, atomic check-and-update, protocol design |

## Quick start (Linux x86-64)
```bash
sudo apt install build-essential nasm gdb strace ltrace valgrind python3-dev python3-setuptools
make all        # build everything (zero warnings with -Wall -Wextra)
make test       # run every test suite (P4 in --fast mode, P5 full scenario demo)
make evidence   # regenerate every log in evidence/ (~4 min: P4 runs in real time)
make report     # rebuild report/Summative_Project_Report.pdf and .docx (needs Docker or pandoc)
make zip        # summative_project_source.zip
make clean
```

## Layout
```
summative_project/
├── README.md              this file
├── Makefile               all | test | evidence | report | zip | clean
├── p1_elf/                program.c, program (stripped), program_debug, commands.gdb, analyze.sh, P1_analysis_report.md
├── p2_asm/                sensor.asm, sensor_readings.txt, tests/
├── p3_pyext/              sensor_processor.c, setup.py, test_sensor_processor.py, benchmark.py, leak_check.py
├── p4_threads/            library.c
├── p5_tcp/                server.c, client.c, common.h, students.txt, tests/
├── evidence/              raw logs for every result cited in the report (+ screenshots/)
├── presentation/          narration script, demo commands, slide outline
└── report/                build_report.sh, report sources, Summative_Project_Report.pdf/.docx
```

## Where the evidence comes from
All logs in `evidence/` were produced by `make evidence` on a native
**x86-64 Ubuntu 24.04** machine (GitHub Actions runner; see
`evidence/environment.txt` for the exact kernel, CPU and tool versions).
The development machine is an Apple Silicon Mac, where x86-64 Linux runs
only under emulation, and `ptrace` (which `strace`/`gdb` need) does not work
under emulation. The workflow file is `.github/workflows/evidence.yml` in
the repository root.
