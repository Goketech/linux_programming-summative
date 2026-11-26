# Optional Slide Outline (6 slides)

1. **Title**: Linux Programming Summative: five systems projects. [YOUR NAME], [STUDENT ID].
2. **P1 ELF**: stripped PIE → entry 0x1140 → `lea rdi,[0x1723]` = main → calls 0x1229 / 0x131b / 0x15c9.
   Sections diagram (.text / .rodata / .data / .bss), PLT → GOT with BIND_NOW, syscall timeline execve → exit_group.
3. **P2 Assembly**: byte-level state machine (digit / CR / LF / other), 4 KB chunked read, int→ASCII by `div 10`; 14 tests pass.
4. **P3 C extension**: five functions, borrowed vs new vs stolen references, O(n) sliding window with compensated sum, benchmark table.
5. **P4 Threads**: bounded buffer of 5, mutex + not_full / not_empty, timeline showing FULL → wait → resume; 15/15/7/8, TSAN clean.
6. **P5 TCP**: thread per client, protocol table, one critical section for check + update (no TOCTOU), race test 20/20 → exactly 5 winners.
