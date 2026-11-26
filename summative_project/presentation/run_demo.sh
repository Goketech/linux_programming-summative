#!/usr/bin/env bash
# run_demo.sh - step-by-step on-screen demo for the recording.
# Usage: bash presentation/run_demo.sh [p1|p2|p3|p4|p5]   (default: all)
# Press Enter to run each command.
set -u
cd "$(dirname "$0")/.."
step() { printf '\n\033[1;32m$ %s\033[0m' "$*"; read -r _; eval "$@"; }

p1() { cd p1_elf
  step "file program"; step "nm program"
  step "readelf -h program | grep -E 'Class|Type|Machine|Entry'"
  step "readelf -S -W program | grep -E ' \.(text|rodata|data|bss|plt|plt.sec|got) '"
  step "objdump -d -M intel program | sed -n '/^    1140:/,/^    1165:/p'"
  step "objdump -d -M intel program | grep -E 'call +(1229|131b|15c9)'"
  step "objdump -d -M intel program | grep -E 'cmp +al,0x44|jl +1347'"
  step "readelf -d program | grep -E 'NEEDED|FLAGS'"
  step "objdump -d -M intel -j .plt.sec program | grep -A3 '<printf@plt>'"
  step "strace ./program 2>&1 >/dev/null | tail -8"
  cd ..; }
p2() { cd p2_asm; step "make -s"; step "cat -A sensor_readings.txt"; step "./sensor"; step "make -s test | tail -4"; cd ..; }
p3() { cd p3_pyext; step "python3 setup.py -q build_ext --inplace"; step "python3 test_sensor_processor.py | head -32"
  step "python3 test_sensor_processor.py | tail -2"; step "python3 benchmark.py"; cd ..; }
p4() { cd p4_threads; step "make -s"; step "./library --fast"; cd ..; }
p5() { cd p5_tcp; make -s
  echo "(start ./server 8080 -r in a second terminal, then press Enter)"; read -r _
  step "./client 127.0.0.1 8080"; step "./client 127.0.0.1 8080 X9999"
  step "python3 tests/proto.py race 127.0.0.1 8080 101 12 5"; cd ..; }

if [ $# -eq 0 ]; then p1; p2; p3; p4; p5; else "$1"; fi
