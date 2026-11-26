# Demo Command Cheat Sheet

Run on a Linux x86-64 machine from `summative_project/`. Build everything
once beforehand with `make all`. `run_demo.sh` runs these blocks in order
and pauses between them.

## Intro
```bash
ls; cat README.md | head -15
```

## P1: ELF (about 1:45)
```bash
cd p1_elf
file program
nm program                                          # "no symbols" -> stripped
readelf -h program | grep -E "Class|Type|Machine|Entry"
readelf -S -W program | grep -E " \.(text|rodata|data|bss|plt|plt.sec|got) "
objdump -d -M intel program | sed -n '/^    1140:/,/^    1165:/p'   # _start -> lea rdi,[main]
objdump -d -M intel program | grep -E "call +(1229|131b|15c9)"      # main's calls = 3 functions
objdump -d -M intel program | grep -E "cmp +al,0x44|jl +1347"       # branch + loop
readelf -d program | grep -E "NEEDED|FLAGS"
objdump -d -M intel -j .plt.sec program | grep -A3 "<printf@plt>"
strace ./program 2>&1 >/dev/null | tail -8
gdb -q -batch -x commands.gdb ./program_debug | sed -n '/D3a/,/D3c/p'   # optional
cd ..
```

## P2: Assembly (about 1:00)
```bash
cd p2_asm
make
cat -A sensor_readings.txt
./sensor
make test | tail -4
cd ..
```

## P3: Python extension (about 1:30)
```bash
cd p3_pyext
python3 setup.py build_ext --inplace | tail -1
python3 test_sensor_processor.py | head -32
python3 test_sensor_processor.py | tail -2
python3 benchmark.py
cd ..
```

## P4: Threads (about 1:30)
```bash
cd p4_threads
make
./library --fast          # ~5 s, same logic; pause on "queue FULL" / "space available"
# alternative: play evidence/p4_sample_output.txt, or record ./library (47 s) and speed it up 4x
cd ..
```

## P5: TCP (about 1:30)
Terminal 1:
```bash
cd p5_tcp && make && ./server 8080 -r
```
Terminal 2:
```bash
cd p5_tcp
./client 127.0.0.1 8080        # S1002 -> 1 -> 2 -> 101 -> 4
./client 127.0.0.1 8080 X9999  # failed authentication
python3 tests/proto.py race 127.0.0.1 8080 101 12 5     # after a fresh restart with -r
```
Back in terminal 1: press Ctrl-C to show the graceful shutdown and the final table.
Alternatively run the whole automated demo: `bash tests/demo.sh | tail -25`.
