# Project 1 - Investigating and Reverse Engineering an ELF Executable

## Purpose
`program.c` is a small bank transaction processing system written as an
analysis target. It is compiled, stripped, and then investigated with
`readelf`, `objdump`, `strace`, `ltrace` and `gdb`. The full analysis
(Parts B, C and D) is in **`P1_analysis_report.md`**.

## Program features (assessment checklist)
| Requirement | Where |
|-------------|-------|
| exactly 3 user functions + `main` | `load_transactions()`, `process_transactions()`, `print_summary()`, `main()` |
| global variables | `.data`: `g_opening_balance`, `g_bank_name`; `.bss`: `g_processed_count`, `g_rejected_count`, `g_total_deposits`, `g_total_withdrawals` |
| `struct Transaction {int id; double amount; char type;}` | top of `program.c` (24 bytes with padding) |
| dynamic memory for ≥ 5 transactions | `calloc(8, sizeof(Transaction))` in `load_transactions` |
| loop | `for` loops in `load_transactions` and `process_transactions` |
| conditional logic | `if (type == 'D') … else { if (amount <= balance) … else rejected }` |
| totals and final balance | `print_summary()` |
| standard library | `printf`, `puts`, `putchar`, `strlen`, `calloc`, `free`, `perror` |
| no leaks | `free(txs)`, checked with valgrind (`evidence/p1/A_valgrind.txt`) and ASan |
| stack local for GDB | `double balance`, `int i` in `process_transactions` |

## Requirements
Linux x86-64, gcc, binutils (`readelf`, `objdump`, `strip`), `strace`,
`ltrace`, `gdb`, `valgrind` (optional), `file`.

## Files
| File | Description |
|------|-------------|
| `program.c` | source |
| `program` | **stripped** binary (the analysis target) |
| `program_debug` | debug build (`-g`) for GDB |
| `Makefile` | `make`, `make test`, `make evidence`, `make clean` |
| `analyze.sh` | runs every analysis command and saves the output to `../evidence/p1/` |
| `commands.gdb` | reproducible GDB session (Part D) |
| `P1_analysis_report.md` | the written analysis |

## Compilation (exactly as the assessment requires)
```bash
gcc -Wall -O0 -fno-inline -o program program.c
strip program
gcc -Wall -O0 -g -fno-inline -o program_debug program.c
# or: make   (also keeps program_unstripped, used only to cross-check the reconstruction)
```
`make test` also checks that the source compiles with zero warnings under
`-Wall -Wextra -Werror`, and that `program` is stripped.

## Execution
```bash
./program
```
No input is needed (the eight transactions are built into the program).

### Expected output
```
ALU Community Bank - transaction processing
  #1001  DEPOSIT        500.00  -> balance   1500.00
  #1002  WITHDRAWAL     200.00  -> balance   1300.00
  #1003  DEPOSIT        250.75  -> balance   1550.75
  #1004  WITHDRAWAL     150.25  -> balance   1400.50
  #1005  DEPOSIT       1200.00  -> balance   2600.50
  #1006  WITHDRAWAL    5000.00  REJECTED (insufficient funds)
  #1007  DEPOSIT        300.00  -> balance   2900.50
  #1008  WITHDRAWAL     400.00  -> balance   2500.50

ALU Community Bank - Summary
============================
Transactions processed : 8
Rejected withdrawals   : 1
Opening balance        :    1000.00
Total deposits         :    2250.75
Total withdrawals      :     750.25
Final balance          :    2500.50
```

## Reproducing the analysis
```bash
make evidence                 # = bash analyze.sh, writes ../evidence/p1/*.txt
# or individual steps:
readelf -h program
readelf -S -W program
readelf -l -W program; readelf -d program; ldd ./program
objdump -d -M intel program
objdump -d -M intel -j .plt -j .plt.sec program; readelf -r -W program
strace ./program; strace -c ./program > /dev/null
gdb -q -batch -x commands.gdb ./program_debug
```

## Troubleshooting
* `strace: ptrace(PTRACE_TRACEME, ...): Operation not permitted`: this
  happens in some containers. Run with `--cap-add=SYS_PTRACE` or on a real
  Linux host. Under x86 emulation on Apple Silicon (Docker/Rosetta),
  `ptrace` does not work at all, so the evidence in this repository was
  captured on a native x86-64 Ubuntu 24.04 machine.
* GDB `break _start` reports two locations: the dynamic loader's `_start`
  and the program's own `_start`. This is expected (see the report).
