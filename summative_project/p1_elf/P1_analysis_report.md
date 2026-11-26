# Project 1 Analysis Report: Reverse Engineering `program`

All outputs below are real. They were captured by `analyze.sh` on a native
x86-64 Ubuntu 24.04 machine (gcc 13.3.0, binutils 2.42, glibc 2.39, strace
6.8, gdb 15.1). The raw files are in `evidence/p1/`, and the file each
excerpt comes from is named next to it. The analysed binary is the
**stripped** `program` (BuildID `9ad58e7c…`). `program_unstripped`, which
has the same BuildID and is byte-identical apart from its symbol tables, was
used **only afterwards** to confirm the reconstruction (section B4.6).

## A. The program under test

`program.c` has `main` plus exactly three user functions:
`load_transactions`, `process_transactions` and `print_summary`. It also
has six globals, the 24-byte `struct Transaction`, a `calloc` of 8 records,
two `for` loops, nested `if/else`, and `free`. Building it exactly as
required:

```
$ gcc -Wall -O0 -fno-inline -o program program.c && strip program
$ gcc -Wall -O0 -g -fno-inline -o program_debug program.c
$ file program
program: ELF 64-bit LSB pie executable, x86-64, version 1 (SYSV), dynamically linked,
interpreter /lib64/ld-linux-x86-64.so.2, BuildID[sha1]=9ad58e7c04eb..., for GNU/Linux 3.2.0, stripped
$ ls -l program program_debug
-rwxr-xr-x 1 runner runner 14488 Nov 26 21:46 program
-rwxr-xr-x 1 runner runner 19696 Nov 26 21:46 program_debug
$ nm program
nm: program: no symbols
```
(`A_build_info.txt`.) valgrind reports `total heap usage: 2 allocs, 2 frees,
4,288 bytes allocated … All heap blocks were freed -- no leaks are possible`
(`A_valgrind.txt`). The two blocks are our `calloc(8, 24)` = 192 bytes and
the 4096-byte stdout buffer that `printf` allocates (see C3). The ASan
build also runs clean (`A_asan.txt`).

## B. Static analysis

### B1. Architecture, ELF type and entry point (`B1_readelf_h.txt`)
```
  Class:                             ELF64
  Data:                              2's complement, little endian
  Type:                              DYN (Position-Independent Executable file)
  Machine:                           Advanced Micro Devices X86-64
  Entry point address:               0x1140
  Number of program headers:         13
  Number of section headers:         29
```
* **Architecture**: 64-bit x86-64 (AMD64), little-endian, System V ABI.
* **Type `DYN` / PIE**: Ubuntu's gcc builds Position-Independent
  Executables by default. A PIE is linked like a shared library. All of its
  addresses are offsets from 0 (the entry point is just `0x1140`), the code
  refers to data RIP-relatively (`[rip+0x…]`), and the kernel loads it at a
  random base address on every run (ASLR). Under gdb, where ASLR is
  disabled, the base is `0x555555554000`, so the entry point becomes
  `0x555555555140`.
* **Entry point `0x1140`** is the start of `.text`: it is `_start`, the C
  runtime start-up code, **not** `main`.

### B2. Sections (`B2_readelf_S.txt`)
```
  [Nr] Name              Type            Address          Off    Size   ES Flg Lk Inf Al
  [11] .rela.plt         RELA            0000000000000730 000730 0000c0 18  AI  6  24  8
  [12] .init             PROGBITS        0000000000001000 001000 00001b 00  AX  0   0  4
  [13] .plt              PROGBITS        0000000000001020 001020 000090 10  AX  0   0 16
  [14] .plt.got          PROGBITS        00000000000010b0 0010b0 000010 10  AX  0   0 16
  [15] .plt.sec          PROGBITS        00000000000010c0 0010c0 000080 10  AX  0   0 16
  [16] .text             PROGBITS        0000000000001140 001140 00068d 00  AX  0   0 16
  [17] .fini             PROGBITS        00000000000017d0 0017d0 00000d 00  AX  0   0  4
  [18] .rodata           PROGBITS        0000000000002000 002000 000229 00   A  0   0 32
  [24] .got              PROGBITS        0000000000003f80 002f80 000080 08  WA  0   0  8
  [25] .data             PROGBITS        0000000000004000 003000 000020 00  WA  0   0  8
  [26] .bss              NOBITS          0000000000004020 003020 000020 00  WA  0   0  8
  Key: W (write), A (alloc), X (execute), I (info)
```

| Section | Purpose | In *this* program |
|---------|---------|-------------------|
| `.text` (AX, 0x68d bytes at 0x1140) | executable machine code | `_start`, the gcc helper stubs, `load_transactions` @0x1229, `process_transactions` @0x131b, `print_summary` @0x15c9, `main` @0x1723 |
| `.rodata` (A, read-only, 0x229 bytes at 0x2000) | constants: string literals, `static const` tables | `"ALU Community Bank"` @0x2020, the `printf` formats @0x2038–0x21b9, `"calloc"` @0x21d6, the `amounts[]` doubles @0x21e0 (`00407f40` = 500.0), `types[] = "DWDWDWDW"` @0x2220 (`B4_rodata.txt`) |
| `.data` (WA, 0x20 bytes, **in the file**) | initialised writable globals | `g_opening_balance` @0x4010 = `00 00 00 00 00 40 8f 40` = **1000.0**; `g_bank_name` @0x4018, a pointer whose value 0x2020 is fixed up at load time by an `R_X86_64_RELATIVE` relocation (`B4_data_bss.txt`, `B6_readelf_r.txt`) |
| `.bss` (WA, `NOBITS`, 0x20 bytes) | zero-initialised globals: they occupy **no space in the file** (file offset 0x3020 = end of `.data`), and the loader maps zeroed memory | `g_processed_count` @0x4028, `g_rejected_count` @0x402c, `g_total_deposits` @0x4030, `g_total_withdrawals` @0x4038 |
| `.plt` (AX) | Procedure Linkage Table: the lazy-binding resolver stub plus one `push n; jmp` entry per imported function | 8 entries (0x1030–0x10a0) |
| `.plt.sec` (AX) | "secure" PLT used with Intel CET/IBT: the stubs the code actually `call`s (`endbr64; jmp [GOT]`) | `free@plt` 0x10c0 … `printf@plt` 0x1110, `calloc@plt` 0x1120, `perror@plt` 0x1130 |
| `.plt.got` | PLT stub for a function referenced through a normal GOT slot | `__cxa_finalize` |
| `.got` (WA, at 0x3f80) | Global Offset Table: one 8-byte slot per external address, filled by `ld.so`. In this binary there is **no separate `.got.plt`**, because with `BIND_NOW` the linker merges the jump slots (0x3f98–0x3fd0) into `.got` | `printf` slot 0x3fc0, `calloc` slot 0x3fc8, `__libc_start_main` slot 0x3fd8 |
| `.init`/`.fini`, `.init_array`/`.fini_array` | code and function-pointer lists run before `main` and after `exit` | `frame_dummy` / `__do_global_dtors_aux` |
| `.interp`, `.dynamic`, `.dynsym`, `.dynstr`, `.rela.*` | information for the dynamic loader (B3, B6) | |

### B3. Statically or dynamically linked? **Dynamically linked.**
Evidence (`B3_readelf_l.txt`, `B3_readelf_d.txt`, `B3_ldd.txt`):
```
  INTERP         0x000318 0x0000000000000318 0x0000000000000318 0x00001c 0x00001c R   0x1
      [Requesting program interpreter: /lib64/ld-linux-x86-64.so.2]
  LOAD           0x000000 0x0000000000000000 ... 0x0007f0 0x0007f0 R   0x1000
  LOAD           0x001000 0x0000000000001000 ... 0x0007dd 0x0007dd R E 0x1000
  LOAD           0x002000 0x0000000000002000 ... 0x000384 0x000384 R   0x1000
  LOAD           0x002d80 0x0000000000003d80 ... 0x0002a0 0x0002c0 RW  0x1000
  GNU_RELRO      0x002d80 0x0000000000003d80 ... 0x000280 0x000280 R   0x1
 0x0000000000000001 (NEEDED)             Shared library: [libc.so.6]
 0x000000000000001e (FLAGS)              BIND_NOW
 0x000000006ffffffb (FLAGS_1)            Flags: NOW PIE
$ ldd ./program
	linux-vdso.so.1 (0x00007fdef1dfa000)
	libc.so.6 => /lib/x86_64-linux-gnu/libc.so.6 (0x00007fdef1a00000)
	/lib64/ld-linux-x86-64.so.2 (0x00007fdef1dfc000)
```
* An `INTERP` segment names the dynamic loader. A static binary has none.
* `.dynamic` lists `NEEDED libc.so.6`.
* `file` says "dynamically linked", and there are imported symbols with
  `R_X86_64_JUMP_SLOT` relocations (B6). `printf` is not inside the 14 KB
  file at all; `ldd` shows where it comes from.
* The four `LOAD` segments are what the kernel maps: R (headers),
  **R E** (code: `.init .plt .plt.got .plt.sec .text .fini`), R (`.rodata`,
  `.eh_frame`), and **RW** (`.init_array … .got .data .bss`). For the RW
  segment `MemSiz` (0x2c0) > `FileSiz` (0x2a0): the 0x20 extra bytes are
  `.bss`, zero-filled by the loader. `GNU_RELRO` and `BIND_NOW` mean the GOT
  is made **read-only** after relocation (the `mprotect(…, PROT_READ)`
  calls in C1). That is *full RELRO*.

### B4. Identifying and reconstructing the functions in the stripped binary

**B4.1 Finding `main`** (`B4_objdump_text.txt`). There are no symbols, so I
start at the entry point 0x1140:
```
    1140:	endbr64
    1144:	xor    ebp,ebp                    ; mark the outermost frame
    1146:	mov    r9,rdx                     ; arg6 = rtld_fini (from ld.so)
    1149:	pop    rsi                        ; arg2 = argc
    114a:	mov    rdx,rsp                    ; arg3 = argv
    114d:	and    rsp,0xfffffffffffffff0     ; 16-byte align the stack (ABI)
    1153:	xor    r8d,r8d                    ; arg5 = init = NULL
    1156:	xor    ecx,ecx                    ; arg4 = fini = NULL
    1158:	lea    rdi,[rip+0x5c4]        # 1723   ; arg1 = &main  <-- main = 0x1723
    115f:	call   QWORD PTR [rip+0x2e73] # 3fd8   ; __libc_start_main via its GOT slot
    1165:	hlt                               ; never reached
```
This is glibc's `_start`. It calls `__libc_start_main(main, argc, argv, init,
fini, rtld_fini, stack_end)`, and the System V ABI passes the first argument
in `rdi`. So the `lea rdi` target, **0x1723, is `main`**. (`readelf -r`
confirms that slot 0x3fd8 is `R_X86_64_GLOB_DAT __libc_start_main`.)

**B4.2 `main` @0x1723 finds the three user functions:**
```
    1723: endbr64 ; push rbp ; mov rbp,rsp ; sub rsp,0x20       ; prologue, 32-byte frame
    172f: mov rax,QWORD PTR fs:0x28 ; mov [rbp-0x8],rax         ; stack-protector canary
    173e: mov DWORD PTR [rbp-0x14],0x0                           ; int count = 0
    1745: mov rax,QWORD PTR [rip+0x28cc]   # 4018 (.data)        ; g_bank_name
    174f: lea rax,[rip+0xa63]              # 21b9 "%s - transaction processing\n"
    175e: call 1110 <printf@plt>
    1763: lea rax,[rbp-0x14] ; mov rdi,rax                       ; arg1 = &count
    176a: call 1229                                              ; FUNCTION 1
    176f: mov [rbp-0x10],rax                                     ; txs = return value
    1773: cmp QWORD PTR [rbp-0x10],0x0 ; jne 1790                ; if (txs == NULL)
    177a: lea rax,[rip+0xa55] # 21d6 "calloc" ; call 1130 <perror@plt> ; return 1
    1790: mov edx,[rbp-0x14] ; mov rax,[rbp-0x10] ; mov esi,edx ; mov rdi,rax
    179c: call 131b                                              ; FUNCTION 2 (txs, count)
    17a1: call 15c9                                              ; FUNCTION 3 ()
    17a6: mov rax,[rbp-0x10] ; mov rdi,rax ; call 10c0 <free@plt>
    17b2: mov eax,0x0                                            ; return 0
    17b7: mov rdx,[rbp-0x8] ; sub rdx,QWORD PTR fs:0x28 ; je 17cb ; call __stack_chk_fail
    17cb: leave ; ret
```
`main` makes exactly three direct `call`s to addresses inside `.text`
(0x1229, 0x131b, 0x15c9). Every other call goes to a `.plt.sec` stub. So
the program has **three user functions**.
```c
int main(void) {                       /* reconstructed */
    int count = 0;                     /* [rbp-0x14] */
    printf("%s - transaction processing\n", g_bank_name);
    Transaction *txs = f_1229(&count); /* [rbp-0x10] */
    if (txs == NULL) { perror("calloc"); return 1; }
    f_131b(txs, count);
    f_15c9();
    free(txs);
    return 0;
}
```

**B4.3 Function @0x1229 (`load_transactions`)**: 1 pointer argument, returns a pointer.
```
    1229: endbr64; push rbp; mov rbp,rsp; sub rsp,0x20     ; prologue
    1235: mov [rbp-0x18],rdi                ; save arg1 (int *count)
    1239: mov esi,0x18                      ; size = 24 = sizeof(struct)
    123e: mov edi,0x8                       ; nmemb = 8
    1243: call 1120 <calloc@plt>            ; calloc(8, 24)
    1248: mov [rbp-0x8],rax                 ; local ptr
    124c: cmp QWORD PTR [rbp-0x8],0x0 ; jne 125d ; mov eax,0 ; jmp 1319  ; NULL -> return NULL
    125d: mov DWORD PTR [rbp-0xc],0x0       ; i = 0
    1264: jmp 1301                          ; jump to the loop test
    1269: ... movsxd rdx,eax; rax=rdx; rax+=rax; rax+=rdx; shl rax,3   ; i*3*8 = i*24 (array index)
    1289: add edx,0x3e9 ; mov [rax],edx     ; txs[i].id = i + 1001     (offset 0)
    12bc: lea rdx,[rip+0xf1d] # 21e0        ; .rodata table of doubles
    12c3: movsd xmm0,[rcx+rdx*1] ; movsd [rax+0x8],xmm0   ; txs[i].amount = amounts[i] (offset 8)
    12ef: lea rcx,[rip+0xf2a] # 2220        ; .rodata "DWDWDWDW"
    12f6: movzx eax,BYTE PTR [rax+rcx*1] ; mov [rdx+0x10],al ; txs[i].type = types[i] (offset 16)
    12fd: add DWORD PTR [rbp-0xc],0x1       ; i++
    1301: cmp DWORD PTR [rbp-0xc],0x7 ; jle 1269   ; while (i <= 7)
    130b: mov rax,[rbp-0x18]; mov DWORD PTR [rax],0x8   ; *count = 8
    1315: mov rax,[rbp-0x8]                 ; return ptr
    1319: leave; ret                        ; epilogue
```
The store offsets 0, 8 and 16, and the stride `i*24`, reveal the struct
layout: `int id` at 0, 4 bytes of padding, `double amount` at 8, `char type`
at 16, padding to 24.
```c
Transaction *load_transactions(int *count) {
    Transaction *t = calloc(8, sizeof(Transaction));   /* 24 bytes each */
    if (!t) return NULL;
    for (int i = 0; i <= 7; i++) {
        t[i].id = 1001 + i; t[i].amount = amounts[i]; t[i].type = types[i];
    }
    *count = 8;
    return t;
}
```

**B4.4 Function @0x131b (`process_transactions`)**: arguments `rdi` = pointer, `esi` = int.
```
    131b: endbr64; push rbp; mov rbp,rsp; sub rsp,0x20
    1327: mov [rbp-0x18],rdi                 ; txs
    132b: mov [rbp-0x1c],esi                 ; count
    132e: movsd xmm0,[rip+0x2cda]  # 4010     ; load the .data double (1000.0)
    1336: movsd [rbp-0x8],xmm0               ; balance = g_opening_balance  (local double)
    133b: mov DWORD PTR [rbp-0xc],0x0        ; i = 0
    1342: jmp 15b9                           ; -> loop condition
    ...   (loop body, analysed in B5)
    15a6: mov eax,[rip+0x2a7c] # 4028 ; add eax,1 ; mov [rip+0x2a73],eax   ; g_processed_count++  (.bss)
    15b5: add DWORD PTR [rbp-0xc],0x1        ; i++
    15b9: mov eax,[rbp-0xc]; cmp eax,[rbp-0x1c]; jl 1347   ; while (i < count)
    15c7: leave; ret
```
Calls inside it: three `printf@plt` (deposit / withdrawal / rejected
formats at 0x2038, 0x2068, 0x2098). Globals written: 0x4030 (deposits),
0x4038 (withdrawals), 0x402c (rejected count), 0x4028 (processed count).
```c
void process_transactions(const Transaction *txs, int count) {
    double balance = g_opening_balance;                    /* [rbp-0x8]  */
    for (int i = 0; i < count; i++) {                      /* [rbp-0xc]  */
        if (txs[i].type == 'D') {                          /* cmp al,0x44 */
            balance += txs[i].amount; g_total_deposits += txs[i].amount;
            printf(fmt_deposit, txs[i].id, txs[i].amount, balance);
        } else if (txs[i].amount <= balance) {             /* comisd; jb  */
            balance -= txs[i].amount; g_total_withdrawals += txs[i].amount;
            printf(fmt_withdrawal, txs[i].id, txs[i].amount, balance);
        } else {
            g_rejected_count++;
            printf(fmt_rejected, txs[i].id, txs[i].amount);
        }
        g_processed_count++;
    }
}
```

**B4.5 Function @0x15c9 (`print_summary`)**: no arguments, nothing returned.
```
    15c9: endbr64; push rbp; mov rbp,rsp; sub rsp,0x20
    15d5: movsd xmm1,[rip+0x2a33] # 4010     ; g_opening_balance
    15dd: movsd xmm0,[rip+0x2a4b] # 4030     ; g_total_deposits
    15e5: addsd xmm0,xmm1
    15e9: movsd xmm1,[rip+0x2a47] # 4038     ; g_total_withdrawals
    15f1: subsd xmm0,xmm1
    15f5: movsd [rbp-0x10],xmm0              ; final = open + dep - wd   (local)
    15fa: mov rax,[rip+0x2a17] # 4018 ; mov rdi,rax ; call 10f0 <strlen@plt>
    1609: mov [rbp-0x8],rax                  ; width = strlen(g_bank_name)
    1617: call 10e0 <puts@plt>               ; puts("")  (0x20d1 = empty string)
    1635: call 1110 <printf@plt>             ; "%s - Summary\n"
    163a: mov QWORD PTR [rbp-0x18],0x0       ; size_t j = 0
    1644: mov edi,0x3d ; call 10d0 <putchar@plt>   ; putchar('=')
    164e: add QWORD PTR [rbp-0x18],0x1
    1653: mov rax,[rbp-0x8]; add rax,0xa; cmp [rbp-0x18],rax; jb 1644  ; j < width+10 (unsigned jb)
    1661: mov edi,0xa ; call 10d0 <putchar@plt>    ; '\n'
    166b..171b: six printf calls; doubles passed in xmm0 with mov eax,1
    1721: leave; ret
```
```c
void print_summary(void) {
    double final = g_opening_balance + g_total_deposits - g_total_withdrawals;
    size_t width = strlen(g_bank_name);
    puts(""); printf("%s - Summary\n", g_bank_name);
    for (size_t j = 0; j < width + 10; j++) putchar('=');
    putchar('\n');
    printf("Transactions processed : %d\n", g_processed_count);  /* ...4 more lines... */
    printf("Final balance          : %10.2f\n", final);
}
```
Note the variadic calling convention: before each `printf`, `eax` holds the
number of vector registers used (`mov eax,0x1` when one double is passed in
`xmm0`, `mov eax,0x2` for two doubles).

**B4.6 Cross-check with the unstripped copy** (`B4_crosscheck_nm.txt`). I did
this only after the reconstruction above:
```
0000000000001229 T load_transactions        0000000000004010 D g_opening_balance
000000000000131b T process_transactions     0000000000004018 D g_bank_name
00000000000015c9 T print_summary            0000000000004028 B g_processed_count
0000000000001723 T main                     000000000000402c B g_rejected_count
00000000000021e0 r amounts.1                0000000000004030 B g_total_deposits
0000000000002220 r types.0                  0000000000004038 B g_total_withdrawals
```
Every address matches the stripped analysis, including the `D` (`.data`)
and `B` (`.bss`) placement of the globals.

### B5. One conditional branch and one loop, line by line
**Conditional: deposit or withdrawal** (`process_transactions`, 0x1347):
```
    1347: mov    eax,DWORD PTR [rbp-0xc]   ; eax = i
    134a: movsxd rdx,eax                   ; sign-extend i to 64 bits
    134d: mov    rax,rdx
    1350: add    rax,rax                   ; rax = 2i
    1353: add    rax,rdx                   ; rax = 3i
    1356: shl    rax,0x3                   ; rax = 24i  = byte offset of txs[i]
    135d: mov    rax,QWORD PTR [rbp-0x18]  ; (rdx = 24i) rax = txs
    1361: add    rax,rdx                   ; rax = &txs[i]
    1364: movzx  eax,BYTE PTR [rax+0x10]   ; eax = txs[i].type (offset 16)
    1368: cmp    al,0x44                   ; compare with 'D' (ASCII 0x44): sets ZF if equal
    136a: jne    143f                      ; not 'D' -> withdrawal branch at 0x143f
    1370: ...                              ; fall through = deposit branch
    138d: movsd  xmm0,QWORD PTR [rax+0x8]  ; xmm0 = txs[i].amount
    1392: movsd  xmm1,QWORD PTR [rbp-0x8]  ; xmm1 = balance
    1397: addsd  xmm0,xmm1                 ; xmm0 = amount + balance  (scalar double add)
    139b: movsd  QWORD PTR [rbp-0x8],xmm0  ; balance = xmm0
    ...
    143a: jmp    15a6                      ; skip the else-part
```
The nested `if` in the withdrawal branch compares two doubles:
```
    145c: movsd  xmm1,QWORD PTR [rax+0x8]  ; xmm1 = amount
    1461: movsd  xmm0,QWORD PTR [rbp-0x8]  ; xmm0 = balance
    1466: comisd xmm0,xmm1                 ; ordered compare, sets CF/ZF like unsigned
    146a: jb     153c                      ; balance < amount -> REJECTED branch
    ...   subsd  xmm0,xmm1                 ; balance -= amount
```
The SSE2 instructions here: `movsd` moves one 64-bit double between memory
and an XMM register, `addsd`/`subsd` add or subtract scalar doubles, and
`comisd` compares two doubles and sets EFLAGS. Floating-point compares set
CF the way unsigned compares do, which is why the compiler uses `jb`
("below") rather than `jl`. The condition `amount <= balance` became "jump
to reject if `balance < amount`".

**Loop: `for (int i = 0; i < count; i++)`**
```
    133b: mov    DWORD PTR [rbp-0xc],0x0    ; INIT:      i = 0  (i lives on the stack at rbp-0xc)
    1342: jmp    15b9                       ; jump straight to the TEST (loop may run 0 times)
    1347: ...                               ; BODY (the if/else above)
    15a6: mov    eax,[rip+0x2a7c] ; add eax,1 ; mov [rip+0x2a73],eax   ; g_processed_count++
    15b5: add    DWORD PTR [rbp-0xc],0x1    ; INCREMENT: i++
    15b9: mov    eax,DWORD PTR [rbp-0xc]    ; TEST:      eax = i
    15bc: cmp    eax,DWORD PTR [rbp-0x1c]   ;            compare with count (arg saved at rbp-0x1c)
    15bf: jl     1347                       ; BACK-EDGE: signed i < count -> repeat the body
    15c5: nop ; nop ; leave ; ret           ; exit the loop and the function
```
This is the standard gcc `-O0` loop shape: initialise, jump to the test at
the bottom, then a conditional backward jump (the back-edge to a lower
address is what identifies a loop). `jl` is a signed comparison because `i`
and `count` are `int`.

### B6. Dynamic linking: PLT, GOT and the dynamic loader
Relocations for the imported functions (`B6_readelf_r.txt`):
```
Relocation section '.rela.plt' at offset 0x730 contains 8 entries:
    Offset             Info             Type               Symbol's Value  Symbol's Name + Addend
0000000000003f98  0000000100000007 R_X86_64_JUMP_SLOT     0000000000000000 free@GLIBC_2.2.5 + 0
0000000000003fc0  0000000800000007 R_X86_64_JUMP_SLOT     0000000000000000 printf@GLIBC_2.2.5 + 0
0000000000003fc8  0000000900000007 R_X86_64_JUMP_SLOT     0000000000000000 calloc@GLIBC_2.2.5 + 0
   (+ putchar, puts, strlen, __stack_chk_fail, perror)
```
What the code calls (`B6_plt.txt`):
```
0000000000001110 <printf@plt>:                       ; in .plt.sec
    1110:	f3 0f 1e fa          	endbr64          ; CET/IBT landing pad
    1114:	ff 25 a6 2e 00 00    	jmp    QWORD PTR [rip+0x2ea6]   # 3fc0   (GOT slot of printf)
0000000000001020 <.plt>:                             ; resolver stub (lazy-binding path)
    1020:	push   QWORD PTR [rip+0x2f62]   # 3f88   ; GOT[1] = link_map
    1026:	jmp    QWORD PTR [rip+0x2f64]   # 3f90   ; GOT[2] = _dl_runtime_resolve
    10a0:	endbr64 ; push 0x7 ; jmp 1020            ; .plt entry for relocation index 7
```
Initial GOT contents in the file (`B6_got.txt`):
```
 3f80 903d0000 00000000 00000000 00000000   ; GOT[0] = &_DYNAMIC (0x3d90), GOT[1]=0
 3f90 00000000 00000000 30100000 00000000   ; GOT[2]=0 ; slot 0x3f98 (free) = 0x1030
 3fc0 80100000 00000000 90100000 00000000   ; printf slot = 0x1080, calloc slot = 0x1090
```
How a call to `printf` works in this binary:

1. `main` executes `call 1110 <printf@plt>`. The compiler cannot know where
   libc will be loaded, so it calls a local stub.
2. The `.plt.sec` stub runs `endbr64` (a valid indirect-branch target for
   Intel CET), then `jmp *[GOT 0x3fc0]`, an indirect jump through the GOT.
3. **What is in that slot depends on the binding mode.** In the file the
   slot holds 0x1080, the address of `.plt` entry #5 (`push 5; jmp 1020`).
   Under classic **lazy binding**, the first call would go there: push the
   relocation index, jump to the resolver stub, which pushes `link_map` and
   jumps to `_dl_runtime_resolve`. That function looks up `printf` in
   libc.so.6, **writes the real address into GOT 0x3fc0**, and jumps to it.
   Every later call would go straight from the stub to libc.
4. **This binary, however, is linked with `BIND_NOW` / `FLAGS_1: NOW`**
   (Ubuntu's default `-z now`, together with `-z relro`). So `ld.so` resolves
   **all** `JUMP_SLOT`s at start-up, before `_start` runs. The
   `LD_DEBUG=bindings` run shows every binding happening before any output
   (`B6_unresolved_libc.txt`):
   ```
   binding file ./program [0] to /lib/x86_64-linux-gnu/libc.so.6 [0]: normal symbol `printf' [GLIBC_2.2.5]
   binding file ./program [0] to /lib/x86_64-linux-gnu/libc.so.6 [0]: normal symbol `calloc' [GLIBC_2.2.5]
   ```
   After relocation, `ld.so` calls `mprotect(0x559bdb38a000, 4096, PROT_READ)` on our RELRO page (C1)
   to make the GOT read-only (**full RELRO**). An attacker can then no
   longer overwrite a GOT entry to hijack `printf`. So in this binary the
   first and later calls behave the same: stub → GOT → libc. The
   `.plt`/`push n` lazy path still exists, but it is never used.
5. `__libc_start_main` is not called through a PLT stub at all. `_start`
   does `call [rip+0x2e73]` straight through its GOT slot 0x3fd8
   (`R_X86_64_GLOB_DAT`), filled at load time.

## C. System call analysis with strace

### C1. Full trace (stdout is a terminal) (`C1_strace_tty_raw.txt`, abridged only where marked)
```
execve("./program", ["./program"], 0x7ffea5816fd0 /* 118 vars */) = 0
brk(NULL)                               = 0x559be709d000
mmap(NULL, 8192, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0) = 0x7f930eaeb000
access("/etc/ld.so.preload", R_OK)      = -1 ENOENT (No such file or directory)
openat(AT_FDCWD, "/etc/ld.so.cache", O_RDONLY|O_CLOEXEC) = 3
fstat(3, {st_mode=S_IFREG|0644, st_size=38956, ...}) = 0
mmap(NULL, 38956, PROT_READ, MAP_PRIVATE, 3, 0) = 0x7f930eae1000
close(3)                                = 0
openat(AT_FDCWD, "/lib/x86_64-linux-gnu/libc.so.6", O_RDONLY|O_CLOEXEC) = 3
read(3, "\177ELF\2\1\1\3\0\0\0\0\0\0\0\0\3\0>\0\1\0\0\0\220\243\2\0\0\0\0\0"..., 832) = 832
pread64(3, "\6\0\0\0\4\0\0\0@\0\0\0\0\0\0\0@\0\0\0\0\0\0\0@\0\0\0\0\0\0\0"..., 784, 64) = 784
fstat(3, {st_mode=S_IFREG|0755, st_size=2129424, ...}) = 0
mmap(NULL, 2174352, PROT_READ, MAP_PRIVATE|MAP_DENYWRITE, 3, 0) = 0x7f930e800000
mmap(0x7f930e828000, 1609728, PROT_READ|PROT_EXEC, MAP_PRIVATE|MAP_FIXED|MAP_DENYWRITE, 3, 0x28000) = 0x7f930e828000
mmap(0x7f930e9b1000, 323584, PROT_READ, MAP_PRIVATE|MAP_FIXED|MAP_DENYWRITE, 3, 0x1b1000) = 0x7f930e9b1000
mmap(0x7f930ea00000, 24576, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_FIXED|MAP_DENYWRITE, 3, 0x1ff000) = 0x7f930ea00000
mmap(0x7f930ea06000, 52624, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_FIXED|MAP_ANONYMOUS, -1, 0) = 0x7f930ea06000
close(3)                                = 0
mmap(NULL, 12288, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0) = 0x7f930eade000
arch_prctl(ARCH_SET_FS, 0x7f930eade740) = 0
set_tid_address(0x7f930eadea10)         = 4132
set_robust_list(0x7f930eadea20, 24)     = 0
rseq(0x7f930eadf060, 0x20, 0, 0x53053053) = 0
mprotect(0x7f930ea00000, 16384, PROT_READ) = 0
mprotect(0x559bdb38a000, 4096, PROT_READ) = 0
mprotect(0x7f930eb2b000, 8192, PROT_READ) = 0
prlimit64(0, RLIMIT_STACK, NULL, {rlim_cur=16384*1024, rlim_max=RLIM64_INFINITY}) = 0
munmap(0x7f930eae1000, 38956)           = 0
fstat(1, {st_mode=S_IFCHR|0620, st_rdev=makedev(0x88, 0), ...}) = 0
getrandom("\x5e\x78\x76\xff\x63\x94\xa2\x7b", 8, GRND_NONBLOCK) = 8
brk(NULL)                               = 0x559be709d000
brk(0x559be70be000)                     = 0x559be70be000
write(1, "ALU Community Bank - transaction"..., 44) = 44
write(1, "  #1001  DEPOSIT        500.00  "..., 53) = 53
   ... (one write per output line, 18 in total) ...
write(1, "Final balance          :    2500"..., 36) = 36
exit_group(0)                           = ?
+++ exited with 0 +++
```
`strace -c ./program > /dev/null` (`C3_strace_c.txt`) counts **35 system
calls of 19 distinct kinds**: `mmap` ×8, `mprotect` ×3, `brk` ×3, `fstat`
×3, `openat` ×2, `pread64` ×2, `close` ×2, one each of `execve`, `access`,
`read`, `munmap`, `arch_prctl`, `set_tid_address`, `set_robust_list`,
`rseq`, `prlimit64`, `getrandom`, `write`, and `ioctl`. (`exit_group` never
returns, so `-c` does not list it.) The extra `ioctl` appears because stdout
was `/dev/null` in this run: that is a character device, so stdio asks
`ioctl(TCGETS)` whether it is a terminal, gets `ENOTTY` (the "1 error"), and
chooses full buffering.

### C2. Classification
| Phase | System calls (in order) | What they do here |
|-------|-------------------------|-------------------|
| **Program start-up / loading** | `execve` | the kernel replaces the shell's child with `./program`, maps its LOAD segments and the INTERP (`ld.so`), builds the stack (argc/argv/envp/auxv) and jumps to `ld.so`'s `_start` |
| | `access("/etc/ld.so.preload")`, `openat("/etc/ld.so.cache")`, `fstat`, `mmap`, `close` | `ld.so` looks for preloads, then reads the library cache to locate `libc.so.6` |
| | `openat(libc.so.6)`, `read` (ELF header, 832 B), `pread64` (program headers), `fstat`, 4× `mmap(... MAP_FIXED ...)`, `close` | maps libc's segments: R, **R-X** (code), R (rodata), RW (data), plus anonymous zeroed `.bss` |
| | `arch_prctl(ARCH_SET_FS)`, `set_tid_address`, `set_robust_list`, `rseq`, `prlimit64`, `getrandom` | thread-local storage (the `fs` register, which holds the stack canary read by `fs:0x28` in `main`), thread bookkeeping, stack limit query, and a random value requested by glibc during malloc initialisation (it appears right before the first `brk`) |
| **Memory management** | `mmap(NULL, 8192/12288, …ANONYMOUS)` | `ld.so` private memory, the TLS block |
| | `mprotect(…, PROT_READ)` ×3 | RELRO: libc's and **our** relocated data (GOT, `.dynamic`, `.init_array`) become read-only |
| | `munmap(ld.so.cache)` | the cache is no longer needed |
| | `brk(NULL)`, `brk(+0x21000)` | creates the **heap** (C3) |
| **I/O** | `fstat(1)` | stdio checks whether stdout is a terminal (`S_IFCHR`) to choose its buffering mode |
| | `write(1, …)` ×18 | the output of our `printf`/`puts`/`putchar` calls |
| **Termination** | `exit_group(0)` | `main` returned 0 → `__libc_start_main` calls `exit(0)`, which runs the atexit handlers and flushes stdio, then `_exit` → `exit_group` ends **all threads** of the process with status 0 |

### C3. How `malloc`/`calloc` relate to `brk`/`mmap`
* The `brk(NULL)` → `brk(0x559be70be000)` pair grows the program break by
  **0x21000 = 132 KB**. That is glibc malloc creating its *main arena*. The
  two `mmap(…MAP_ANONYMOUS)` calls before it belong to `ld.so`, not to us.
* Surprisingly, the heap is created **before** our `calloc` runs. The
  stack trace from `strace -k -e trace=brk` (`C6_strace_k_brk.txt`) shows
  why:
  ```
  brk(0x55b654f38000)                     = 0x55b654f38000
   > libc.so.6(malloc+0x126)
   > libc.so.6(_IO_file_doallocate+0x95)     <- stdio allocating stdout's buffer
   > libc.so.6(_IO_printf+0xb3)
   > .../p1_elf/program() [0x1763]           <- return address after the first printf in main
  ```
  The first `printf` in `main` makes stdio `malloc` a buffer for stdout,
  which initialises the heap. Our `calloc(8, 24)` (192 bytes, seen in
  `ltrace`: `program->calloc(8, 24) = 0x55729543e2b0`, `C7_ltrace.txt`) is
  then carved from the existing 132 KB arena **without any system call**.
  There is no `brk` or `mmap` between the first and second `write`, and the
  same is true for `free`. malloc only asks the kernel for more memory when
  the arena runs out. Large requests (≥ 128 KB by default,
  `M_MMAP_THRESHOLD`) would get their own `mmap`. That matches valgrind's
  "2 allocs": the stdout buffer and our array.
* `strace -e trace=memory` (`C4_strace_memory.txt`) lists exactly the same
  memory calls: no memory system call is attributable to `calloc`.

### C4. How `printf` relates to `write` (buffering)
`printf` is a library function. It formats into the stdio buffer in user
space, and only `write(1, …)` actually transfers bytes to the kernel.
* **stdout is a terminal (C1)**: `fstat(1)` returns `S_IFCHR`, a tty, so
  stdout is **line-buffered**. The buffer is flushed at every `'\n'`,
  giving **18 `write` calls**, one per output line.
* **stdout is a pipe** (`strace -o … ./program | cat`, `C2_strace_pipe_raw.txt`):
  ```
  fstat(1, {st_mode=S_IFIFO|0600, st_size=0, ...}) = 0
  getrandom("\x74\x12\xd4\x58\xe5\x2c\xce\x2c", 8, GRND_NONBLOCK) = 8
  brk(NULL)                               = 0x556450b65000
  brk(0x556450b86000)                     = 0x556450b86000
  write(1, "ALU Community Bank - transaction"..., 734) = 734
  exit_group(0)                           = ?
  ```
  A FIFO makes stdout **fully buffered** (4096-byte buffer). All 734 bytes
  are written by **one `write`**, issued when `exit()` flushes stdio just
  before `exit_group`. The same effect shows up under gdb (Part D), where the
  program's output appears all at once at exit.

### C5. Termination
`exit_group(0) = ?` followed by `+++ exited with 0 +++`. `exit_group`
terminates every thread in the process (glibc's `_exit` uses it rather than
`exit`, which ends only one thread). It never returns, hence the `?`.

## D. Dynamic analysis with GDB
Script: `commands.gdb`. Run: `gdb -q -batch -x commands.gdb ./program_debug`.
Full output: `D_gdb_output.txt`. gdb disables ASLR, so the PIE base is
`0x555555554000`.

### D1. Breakpoints
```
Breakpoint 1 at 0x1140                       (_start; resolves to 2 locations once running)
Breakpoint 2 at 0x172f: file program.c, line 114.          (main, after the prologue)
Breakpoint 3 at 0x132e: file program.c, line 70.           (process_transactions)
Breakpoint 4 at 0x15a6: file program.c, line 90.  stop only if i == 2   (inside the loop)
```
`break _start` hit **two different `_start` functions**, which shows the
loading order:
```
Breakpoint 1.2, 0x00007ffff7fe4530 in _start () from /lib64/ld-linux-x86-64.so.2
=> 0x7ffff7fe4530 <_start>:	mov    rdi,rsp
   0x7ffff7fe4533 <_start+3>:	call   0x7ffff7fe51c0 <_dl_start>
Breakpoint 1.1, 0x0000555555555140 in _start ()
=> 0x555555555140 <_start>:	endbr64
   0x555555555158 <_start+24>:	lea    rdi,[rip+0x5c4]        # 0x555555555723 <main>
   0x55555555515f <_start+31>:	call   QWORD PTR [rip+0x2e73]        # 0x555555557fd8
```
The kernel first transfers control to the **dynamic loader's** entry point.
`ld.so` maps libc, performs all relocations (BIND_NOW), then jumps to **our**
`_start` at base + 0x1140 = `0x555555555140`. The `lea rdi` there points to
`main` at `0x555555555723`, which is exactly what was deduced statically in
B4.1. At that moment the stack holds what the kernel built:
```
0x7fffffffd500:	0x0000000000000001	0x00007fffffffda77     <- argc = 1, argv[0]
0x7fffffffd510:	0x0000000000000000	0x00007fffffffdae8     <- argv[1] = NULL, envp[0]
0x7fffffffda77:	"/home/runner/.../p1_elf/program_debug"
```
and `info proc mappings` shows **no `[heap]` yet**: only the five program
mappings, libc, ld.so, `[stack]` and `[vdso]`.

### D2. Call stack inside the user function
```
Breakpoint 3, process_transactions (txs=0x55555555a2b0, count=8) at program.c:70
#0  process_transactions (txs=0x55555555a2b0, count=8) at program.c:70
#1  0x00005555555557a1 in main () at program.c:125
Stack level 0, frame at 0x7fffffffd3c0:
 rip = 0x55555555532e in process_transactions (program.c:70); saved rip = 0x5555555557a1
 called by frame at 0x7fffffffd3f0
 Arglist at 0x7fffffffd3b0, args: txs=0x55555555a2b0, count=8
 Saved registers:
  rbp at 0x7fffffffd3b0, rip at 0x7fffffffd3b8
```
The saved return address `0x5555555557a1` is base + 0x17a1, the instruction
right after `call 131b` in `main` (B4.2). The frames are linked through the
saved `rbp` values: process_transactions' `rbp` is 0x7fffffffd3b0, and main's
frame is at 0x7fffffffd3f0. main itself was called from libc
(`saved rip = 0x7ffff7c2a1ca`, an address inside libc's code mapping 0x7ffff7c28000–0x7ffff7db1000).

### D3. Inspecting variables
**Local (stack) variables**, stopped on loop iteration `i == 2`:
```
i = 2
balance = 1550.75                       ; 1000 + 500 - 200 + 250.75 (transaction #1003 is done)
$3 = (double *) 0x7fffffffd3a8          ; &balance  = rbp - 0x8
$4 = (int *) 0x7fffffffd3a4             ; &i        = rbp - 0xc
$5 = (void *) 0x7fffffffd3b0            ; $rbp
$6 = (void *) 0x7fffffffd390            ; $rsp      = rbp - 0x20 (sub rsp,0x20)
0x7fffffffd390:	0x0000000800000000	0x000055555555a2b0   ; [rbp-0x1c]=count=8, [rbp-0x18]=txs
0x7fffffffd3a0:	0x0000000200000000	0x40983b0000000000   ; [rbp-0xc]=i=2, [rbp-0x8]=balance
0x7fffffffd3b0:	0x00007fffffffd3e0	0x00005555555557a1   ; saved rbp of main, return address
```
`0x40983b0000000000` is the IEEE-754 encoding of 1550.75. This memory dump
*is* the frame layout reconstructed from the disassembly in B4.4.

**Heap records** (the `calloc`'d array):
```
$7 = (const Transaction *) 0x55555555a2b0
$8 = 24                                                   ; sizeof(Transaction)
$9 = {{id = 1001, amount = 500, type = 68 'D'}, {id = 1002, amount = 200, type = 87 'W'},
      {id = 1003, amount = 250.75, type = 68 'D'}, ... {id = 1008, amount = 400, type = 87 'W'}}
$10 = {id = 1003, amount = 250.75, type = 68 'D'}          ; txs[2]
$11 = (const Transaction *) 0x55555555a2e0                ; &txs[2] = txs + 2*24 (0x30)
0x55555555a2b0:	0x00000000000003e9	0x407f400000000000    ; id 1001 (+4 pad) | 500.0
0x55555555a2c0:	0x0000000000000044	0x00000000000003ea    ; 'D' (+7 pad)     | id 1002
0x55555555a2d0:	0x4069000000000000	0x0000000000000057    ; 200.0            | 'W'
```
Each record is exactly 3 quadwords. The padding bytes are zero because
`calloc` zero-fills memory.

**Global variables:**
```
$12 = 1000                         $13 = (double *) 0x555555558010 <g_opening_balance>
g_opening_balance in section .data of .../program_debug
$15 = (const char **) 0x555555558018 <g_bank_name>   -> $14 = 0x555555556020 "ALU Community Bank"  (.rodata)
$16 = 2                            $17 = (int *) 0x555555558028 <g_processed_count>
g_processed_count in section .bss of .../program_debug
$18 = 750.75                       $19 = (double *) 0x555555558030 <g_total_deposits>
Symbol "g_total_deposits" is static storage at address 0x555555558030.
0x555555558030 <g_total_deposits>:	0x4087760000000000	0x4069000000000000  ; 750.75 | 200.0 (withdrawals)
```
After `finish`, back in main: `g_processed_count = 8`,
`g_total_deposits = 2250.75`, `g_total_withdrawals = 750.25`,
`g_rejected_count = 1`.

### D4. Stack, heap and global memory, using the program's real addresses
`info proc mappings` at the loop breakpoint:
```
      0x555555554000     0x555555555000     0x1000        0x0  r--p   program_debug   (ELF headers, .dynsym)
      0x555555555000     0x555555556000     0x1000     0x1000  r-xp   program_debug   (.text: code)
      0x555555556000     0x555555557000     0x1000     0x2000  r--p   program_debug   (.rodata)
      0x555555557000     0x555555558000     0x1000     0x2000  r--p   program_debug   (RELRO: .got, read-only now)
      0x555555558000     0x555555559000     0x1000     0x3000  rw-p   program_debug   (.data + .bss)
      0x555555559000     0x55555557a000    0x21000        0x0  rw-p   [heap]
      0x7ffff7c00000 ... 0x7ffff7e06000                              libc.so.6 (r--, r-x, r--, r--, rw-)
      0x7ffffffdd000     0x7ffffffff000    0x22000        0x0  rw-p   [stack]
```

| | Global / static data | Heap | Stack |
|---------------|-------------------------------|---------------------------|---------------------------|
| **Example** | `g_opening_balance` @ `0x555555558010` (.data), `g_total_deposits` @ `0x555555558030` (.bss) | `txs` = `0x55555555a2b0` (8 × 24 B) | `balance` @ `0x7fffffffd3a8`, `i` @ `0x7fffffffd3a4`, `count` (main) @ `0x7fffffffd3cc` |
| **Region** | the program's own rw-p mapping at base+0x4000 (file offset 0x3000), the last LOAD segment | `[heap]` 0x555555559000–0x55555557a000, just above the program image | `[stack]` near the top of user space, 0x7ffffffdd000–0x7ffffffff000 |
| **Created by** | the kernel/loader from the ELF file (`.data` copied from the file, `.bss` zero-filled) | glibc malloc via `brk` (132 KB arena, C3) | the kernel at `execve`, then each `call` + `push rbp; sub rsp,N` |
| **Lifetime** | the whole program run | from `calloc` until `free` (managed manually by the programmer) | until the function returns (`leave; ret`) |
| **Growth** | fixed size (0x20 + 0x20 bytes) | grows **upwards** (`brk` moves the break to higher addresses) | grows **downwards**: main's frame is at 0x7fffffffd3e0, the callee's lower at 0x7fffffffd3b0 |
| **Managed by** | compiler/linker (fixed addresses relative to the PIE base) | the allocator (malloc metadata lives just before each chunk) | the compiler (fixed `rbp` offsets) and the CPU (`call`/`ret`) |
| **Size limit** | as linked | virtual memory | `RLIMIT_STACK` = 8 MB by default (the `prlimit64` call in strace reports 16 MB on this runner) |

Because the program is a PIE, the code, data and heap all sit near
`0x5555…` (under gdb) or a random `0x55…`/`0x56…` base (in the strace runs:
heap `0x559be709d000`). Shared libraries and the stack sit near the top of
the 47-bit user address space, `0x7f…`.

## E. End-to-end: from `execve` to `exit_group`
1. **`execve("./program")`**: the kernel reads the ELF header, maps the four
   `LOAD` segments at a random PIE base, sees `INTERP` and also maps
   `/lib64/ld-linux-x86-64.so.2`, creates the stack with
   argc/argv/envp/auxv, and jumps to **ld.so's `_start`** (gdb Breakpoint
   1.2).
2. **The dynamic loader** reads `.dynamic`, finds `NEEDED libc.so.6` via
   `ld.so.cache`, and `mmap`s its segments. It applies the relocations:
   `R_X86_64_RELATIVE` (for example the `g_bank_name` pointer),
   `GLOB_DAT` (`__libc_start_main`), and all `JUMP_SLOT`s immediately
   (BIND_NOW). It sets up TLS (`arch_prctl`), makes the RELRO regions
   read-only (`mprotect`), and jumps to the program's **`_start`**
   (base+0x1140).
3. **`_start`** clears `rbp`, takes argc/argv off the stack, aligns `rsp`,
   and calls `__libc_start_main(main, …)` through the GOT.
4. **`__libc_start_main`** initialises libc (stdio, atexit, the stack-guard
   canary at `fs:0x28`, `.init_array`) and calls **`main`**.
5. **`main`** → `printf` (first use of stdout: `fstat(1)`, then malloc
   creates the heap with `brk`) → `load_transactions` (`calloc`, served
   from the heap without a syscall) → `process_transactions` (loop and
   branches, SSE arithmetic, `printf` → buffered → `write`) →
   `print_summary` → `free` → `return 0`.
6. **`exit(0)`** runs the `.fini_array` and atexit handlers, flushes stdio
   (the single `write` when stdout is a pipe), then **`exit_group(0)`**. The
   kernel tears down the address space and reports status 0 to the parent.
