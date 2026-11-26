# Project 2 - NASM sensor validation
EVID = ../evidence

.PHONY: all test evidence clean

all: sensor

sensor: sensor.o
	ld -o sensor sensor.o

sensor.o: sensor.asm
	nasm -f elf64 -g -F dwarf -w+all sensor.asm -o sensor.o

test: sensor
	bash tests/run_tests.sh

evidence: sensor
	mkdir -p $(EVID)/p2
	bash tests/evidence.sh > $(EVID)/p2_execution.txt 2>&1
	bash tests/run_tests.sh > $(EVID)/p2/test_results.txt 2>&1; echo "exit=$$?" >> $(EVID)/p2/test_results.txt
	{ nasm -v; ld -v; file sensor; ls -l sensor; readelf -h sensor | grep -E 'Type|Entry|Machine'; readelf -S -W sensor | grep -E '\.text|\.data|\.bss'; ldd sensor; true; } > $(EVID)/p2/build_info.txt 2>&1
	-strace -c ./sensor > $(EVID)/p2/strace_c.txt 2>&1
	-strace ./sensor > $(EVID)/p2/strace.txt 2>&1

clean:
	rm -f sensor sensor.o
