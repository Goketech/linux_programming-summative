# Linux Programming Summative

Five Linux programming projects in C, x86-64 assembly and Python.
All the code is in [`summative_project/`](summative_project/).

## Projects

| # | Project | What it does |
|---|---------|--------------|
| 1 | [ELF analysis](summative_project/p1_elf/) | A small bank program in C, compiled and stripped, then analysed with `readelf`, `objdump`, `strace`, `ltrace` and `gdb` |
| 2 | [Assembly sensor checker](summative_project/p2_asm/) | Reads sensor values from a file and checks them, using only Linux system calls (no C library) |
| 3 | [Python C extension](summative_project/p3_pyext/) | A Python module written in C that filters and summarises sensor data faster than plain Python |
| 4 | [Library reservations](summative_project/p4_threads/) | A producer/consumer program using threads, a mutex and condition variables |
| 5 | [Event registration server](summative_project/p5_tcp/) | A TCP server that handles many clients at once and never overbooks an event |

Each project folder has its own README with build steps and details.

## Requirements

Linux x86-64 (tested on Ubuntu 24.04).

```bash
sudo apt install build-essential nasm gdb strace ltrace valgrind python3-dev python3-setuptools
```

## Build and test

```bash
cd summative_project
make all     # build all projects
make test    # run all tests
make clean   # remove build files
```

## Other folders

- `summative_project/report/` – the written report (PDF and DOCX)
- `summative_project/evidence/` – logs and screenshots from the test runs
- `summative_project/presentation/` – presentation script and demo commands
