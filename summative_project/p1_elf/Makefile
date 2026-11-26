# Project 1 - ELF reverse engineering target
CC      ?= gcc

.PHONY: all test evidence clean

all: program program_debug program_unstripped

# The analysed binary: compiled exactly as required, then stripped.
program: program.c
	$(CC) -Wall -O0 -fno-inline -o program program.c
	cp program program_unstripped
	strip program

# Kept only to cross-check the reconstruction (never the analysis target).
program_unstripped: program

# Debug build for GDB (Part D).
program_debug: program.c
	$(CC) -Wall -O0 -g -fno-inline -o program_debug program.c

# Zero-warning check with the strict flag set + run.
test: all
	$(CC) -Wall -Wextra -Werror -O0 -fno-inline -fsyntax-only program.c
	./program
	@file program | grep -q ', stripped' && echo "OK: program is stripped"

evidence: all
	bash analyze.sh

clean:
	rm -f program program_debug program_unstripped program_asan
