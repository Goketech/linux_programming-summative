#!/usr/bin/env bash
# analyze.sh - capture every piece of Project 1 evidence (static analysis,
# strace, gdb, valgrind) into ../evidence/p1/. Must run on Linux x86-64.
set -u
cd "$(dirname "$0")"
OUT=../evidence/p1
mkdir -p "$OUT"

run() {  # run <outfile> <command...>  : log the command line, then its output
    local f="$OUT/$1"; shift
    { echo "\$ $*"; "$@" 2>&1; echo "[exit status: $?]"; } > "$f"
}

echo "== Part A: build artefacts"
{
    echo "\$ file program program_debug program_unstripped"; file program program_debug program_unstripped
    echo; echo "\$ ls -l program program_debug program_unstripped"; ls -l program program_debug program_unstripped
    echo; echo "\$ nm program"; nm program 2>&1
    echo; echo "\$ ./program"; ./program
} > "$OUT/A_build_info.txt" 2>&1

echo "== Part B: static analysis of the STRIPPED binary"
run B1_readelf_h.txt          readelf -h program
run B2_readelf_S.txt          readelf -S -W program
run B3_readelf_l.txt          readelf -l -W program
run B3_readelf_d.txt          readelf -d program
run B3_ldd.txt                ldd ./program
run B3_file.txt               file -L program /lib/x86_64-linux-gnu/libc.so.6
run B4_objdump_d_full.txt     objdump -d -M intel program
run B4_objdump_text.txt       objdump -d -M intel -j .text program
run B4_rodata.txt             objdump -s -j .rodata program
run B4_data_bss.txt           objdump -s -j .data program
run B6_plt.txt                objdump -d -M intel -j .plt -j .plt.sec -j .plt.got program
run B6_readelf_r.txt          readelf -r -W program
run B6_got.txt                objdump -s -j .got -j .got.plt program
run B6_dynsym.txt             readelf --dyn-syms -W program
run B6_unresolved_libc.txt    bash -c "LD_DEBUG=bindings ./program 2>&1 >/dev/null | grep -E 'symbol \`(printf|puts|calloc|free|strlen|putchar)' "
# cross-check with the unstripped copy (used ONLY to confirm our reconstruction)
run B4_crosscheck_nm.txt      bash -c "nm -n program_unstripped | grep -E ' [TtDdBbRr] '"
run B4_crosscheck_objdump.txt objdump -d -M intel --no-show-raw-insn program_unstripped
run B5_debug_source_asm.txt   objdump -d -S -M intel --no-show-raw-insn program_debug

echo "== Part C: strace"
run C1_strace_terminal.txt    script -qec "strace -o $OUT/C1_strace_tty_raw.txt ./program" /dev/null
run C2_strace_pipe.txt        bash -c "strace -o $OUT/C2_strace_pipe_raw.txt ./program | cat"
cp "$OUT/C2_strace_pipe_raw.txt" "$OUT/strace.txt"
run C3_strace_c.txt           bash -c "strace -c ./program > /dev/null"
run C4_strace_memory.txt      bash -c "strace -e trace=memory ./program > /dev/null"
run C5_strace_tt.txt          strace -tt -T -f ./program
run C6_strace_k_brk.txt       bash -c "strace -k -e trace=brk ./program 2>&1 >/dev/null | head -80"
run C7_ltrace.txt             ltrace -S -e calloc+free+printf+puts+strlen ./program

echo "== Part D: gdb"
run D_gdb_output.txt          gdb -q -batch -x commands.gdb ./program_debug
cp commands.gdb "$OUT/commands.gdb"

echo "== Memory check"
run A_valgrind.txt            valgrind --leak-check=full --error-exitcode=9 ./program
gcc -Wall -Wextra -O0 -g -fno-inline -fsanitize=address -o program_asan program.c
run A_asan.txt                ./program_asan
rm -f program_asan
echo "evidence written to $OUT"
