# Project 2 - Sensor Data Validation in x86-64 Assembly

## Purpose
`sensor` is a stand-alone x86-64 Linux program written in NASM assembly. It
reads sensor readings from `sensor_readings.txt` (one reading per line),
validates each record and prints counts and statistics. It uses **no C
library**: it talks to the kernel only through raw `syscall`s (`open`=2,
`read`=0, `write`=1, `close`=3, `exit`=60).

## Requirements
* Linux x86-64
* NASM 2.x (`nasm -v`), GNU `ld` (binutils)
* Optional: `python3` (for the cross-validation tests), `strace`

Verified with NASM 2.16.01 and GNU ld 2.42 on Ubuntu 24.04 x86-64. See
`evidence/p2/build_info.txt` for the exact versions.

## Files
| File | Description |
|------|-------------|
| `sensor.asm` | the program (heavily commented) |
| `sensor_readings.txt` | sample input (valid and invalid records) |
| `Makefile` | `make`, `make test`, `make evidence`, `make clean` |
| `tests/run_tests.sh` | 14 automated test cases |
| `tests/reference.py` | independent Python implementation used to cross-check the output |
| `tests/evidence.sh` | produces the terminal transcript `evidence/p2_execution.txt` |

## Compilation
```bash
nasm -f elf64 -g -F dwarf sensor.asm -o sensor.o
ld -o sensor sensor.o
# or simply:
make
```
The result is a statically linked ELF executable with no dependencies
(`ldd sensor` prints "not a dynamic executable").

## Execution
```bash
./sensor                    # reads ./sensor_readings.txt
./sensor path/to/file.txt   # optional: read another file
make test                   # run the automated tests
```

## Input format
One record per line. Line endings may be `\n` (Unix) or `\r\n` (Windows).

| Record | Classification | Reason |
|--------|----------------|--------|
| `0`, `42`, `100` | valid | digits only, 0-100 inclusive |
| `007` | valid (= 7) | leading zeros are accepted |
| `101`, `1000`, `99999999999999999999` | invalid | out of range (no overflow: accumulation stops above 100) |
| `-5`, `+5`, `3.5` | invalid | sign or decimal point not allowed |
| ` 5`, `5 ` | invalid | whitespace is **not** trimmed (only one trailing `\r` is stripped) |
| `abc`, `12a` | invalid | non-digit characters |
| empty line in the middle of the file | invalid record | it is a line with no digits |
| final `\n` at end of file | not a record | a file ending in a newline does not create an extra empty record |
| last line without `\n` | counted | EOF also ends a record |
| empty file | 0 records | Minimum/Maximum shown as `N/A` |

## Expected output
For the provided `sensor_readings.txt`:
```
22
18
abc
30
105
25
```
```
$ ./sensor
Total records: 6
Valid measurements: 4
Invalid measurements: 2
Sum of valid measurements: 95
Minimum measurement: 18
Maximum measurement: 30
```
With no valid readings (for example an empty file):
```
Total records: 0
Valid measurements: 0
Invalid measurements: 0
Sum of valid measurements: 0
Minimum measurement: N/A
Maximum measurement: N/A
```
Missing file: `Error: cannot open sensor_readings.txt` goes to **stderr** and
the exit status is **1**. A read error (for example the name is a
directory) prints `Error: failed to read sensor_readings.txt` and exits with
status **2**.

## Design
* **File reading in chunks:** `read()` fills a 4096-byte buffer in a loop
  until it returns 0, so the file can be any size. Every byte goes through
  `parse_char`, a small **state machine** whose state (`cur_value`,
  `cur_digits`, `cur_bad`, `in_record`, `cr_pending`) is kept in `.bss`.
  A record can therefore span two chunks (tested with a 5000-line file).
* **Record extraction:** `'\n'` triggers `finish_record`. A `'\r'` is held
  back (`cr_pending`). If the next byte is `'\n'` it was a CRLF ending, so it
  is dropped; otherwise the line is marked invalid.
* **Numeric conversion:** `value = value*10 + (c - '0')`. If the value is
  already above 100, the program stops accumulating, so even a 20-digit
  number cannot overflow 64 bits.
* **Statistics:** count, sum, min and max are updated with unsigned compares
  (`jae`/`jbe`). `min_value` starts at `0xFFFF...` (largest unsigned value).
* **Output:** `print_number` converts an integer to ASCII by repeated `div`
  by 10, storing the digits right-to-left. `print_string` computes the
  length and loops on `write()` until every byte is written.
* **Sections:** `.data` holds the messages and the initial minimum, `.bss`
  holds the buffer and counters, and `.text` holds the code. The
  subroutines (`parse_char`, `finish_record`, `print_report`,
  `print_number`, `print_string`, ...) use `call`/`ret`, take their
  arguments in `rdi`/`rsi`, and never modify the callee-saved registers
  `rbx`/`r12`/`r13`, which hold the main loop state.

## Tests (`make test`)
Each case runs in a fresh temporary directory, and its output is compared
both with a hand-written expectation and with `tests/reference.py`:
01 sample file, 02 CRLF, 03 empty lines (leading, middle, trailing), 04 empty
file, 05 all invalid (N/A), 06 boundaries 0/100/101/-1/1000/overflow, 07 no
trailing newline, 08 leading zeros, 09 single newline, 10 lone CR, 11
large file (>4 KB, 5000 lines), 12 missing file (exit 1), 13 read error
(exit 2), 14 file name passed as an argument. The captured results are in
`evidence/p2/test_results.txt` and `evidence/p2_execution.txt`.

## Troubleshooting
* `nasm: command not found`: install it (`sudo apt install nasm`).
* `ld: i386 architecture of input file ... is incompatible`: use
  `-f elf64` (not `elf32`).
* `Error: cannot open sensor_readings.txt`: run the program from the
  directory that contains the file, or pass the path as an argument.
