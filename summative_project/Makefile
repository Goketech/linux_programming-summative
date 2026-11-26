# Linux Programming Summative - top-level Makefile
#   make all       build every project
#   make test      run every project's test suite (P4 in --fast mode)
#   make evidence  regenerate ALL evidence logs in evidence/ (Linux x86-64 only;
#                  takes ~4 minutes because P4 runs in real time)
#   make report    rebuild report/Summative_Project_Report.pdf (+ .docx)
#   make zip       create summative_project_source.zip
#   make clean     remove build products
PROJECTS = p1_elf p2_asm p3_pyext p4_threads p5_tcp

.PHONY: all test evidence env report zip clean

all:
	for p in $(PROJECTS); do $(MAKE) -C $$p all || exit 1; done

test: all
	$(MAKE) -C p1_elf test
	$(MAKE) -C p2_asm test
	$(MAKE) -C p3_pyext test
	$(MAKE) -C p4_threads test
	$(MAKE) -C p5_tcp test

env:
	mkdir -p evidence
	{ echo "\$$ uname -a"; uname -a; echo; echo "\$$ cat /etc/os-release"; grep PRETTY /etc/os-release; \
	  echo; echo "\$$ lscpu | head"; lscpu | grep -E 'Architecture|Model name|^CPU\(s\)'; \
	  echo; echo "\$$ gcc --version"; gcc --version | head -1; echo; echo "\$$ nasm -v"; nasm -v; \
	  echo; echo "\$$ ld -v"; ld -v; echo; echo "\$$ python3 --version"; python3 --version; \
	  echo; echo "\$$ gdb --version"; gdb --version | head -1; echo; echo "\$$ strace -V"; strace -V | head -1; \
	  echo; echo "\$$ valgrind --version"; valgrind --version; echo; echo "\$$ ldd --version"; ldd --version 2>/dev/null | head -1; \
	  echo; echo "\$$ make --version"; make --version | head -1; } > evidence/environment.txt 2>&1

evidence: env all
	$(MAKE) -C p1_elf evidence
	$(MAKE) -C p2_asm evidence
	$(MAKE) -C p3_pyext evidence
	$(MAKE) -C p5_tcp evidence
	$(MAKE) -C p4_threads evidence
	{ echo "\$$ make clean && make all && make test"; } > evidence/clean_build_note.txt

report:
	bash report/build_report.sh

zip:
	rm -f summative_project_source.zip
	cd .. && zip -r summative_project/summative_project_source.zip summative_project \
	   -x '*/build/*' '*.o' '*.so' '*__pycache__*' '*/server' '*/client' '*/server_tsan' \
	      '*/library' '*/library_tsan' '*/sensor' '*/program_unstripped' '*.zip' '*/registrations.txt' \
	      '*/report/_build/*'

clean:
	for p in $(PROJECTS); do $(MAKE) -C $$p clean; done
