# Project 4 - Multithreaded library reservation system
CC     ?= gcc
CFLAGS  = -Wall -Wextra -O2 -pthread
EVID    = ../evidence/p4

.PHONY: all tsan test evidence clean

all: library

library: library.c
	$(CC) $(CFLAGS) -o library library.c

# ThreadSanitizer build (data-race detector)
library_tsan: library.c
	$(CC) -Wall -Wextra -O1 -g -fsanitize=thread -pthread -o library_tsan library.c
tsan: library_tsan

# Quick functional test (--fast: same logic, delays /10, ~5 s)
test: library
	./library --fast | tail -8

# Full evidence: real-time run, 3 repeated runs, TSAN and helgrind
evidence: library library_tsan
	mkdir -p $(EVID)
	./library | tee ../evidence/p4_sample_output.txt
	for i in 1 2 3; do ./library --fast > $(EVID)/repeat_run_$$i.txt; echo "run $$i exit=$$?" ; done | tee $(EVID)/repeat_runs_summary.txt
	grep -H "Invariant\|terminated" $(EVID)/repeat_run_*.txt | tee -a $(EVID)/repeat_runs_summary.txt
	./library_tsan --fast > $(EVID)/tsan_run.txt 2>&1; echo "tsan exit=$$?" >> $(EVID)/tsan_run.txt
	@grep -c "WARNING: ThreadSanitizer" $(EVID)/tsan_run.txt || echo "no ThreadSanitizer warnings" | tee -a $(EVID)/tsan_run.txt
	-valgrind --tool=helgrind ./library --fast > $(EVID)/helgrind_run.txt 2>&1

clean:
	rm -f library library_tsan
