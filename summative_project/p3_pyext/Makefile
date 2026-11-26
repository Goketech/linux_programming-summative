# Project 3 - Python C extension
PY   ?= python3
EVID  = ../evidence/p3

.PHONY: all test evidence clean

all:
	$(PY) setup.py build_ext --inplace

test: all
	$(PY) -X dev test_sensor_processor.py

evidence: all
	mkdir -p $(EVID)
	$(PY) setup.py build_ext --inplace --force 2>&1 | tee $(EVID)/build_log.txt
	$(PY) -X dev test_sensor_processor.py 2>&1 | tee $(EVID)/test_output.txt
	PYTHONMALLOC=debug $(PY) -X dev test_sensor_processor.py > $(EVID)/test_pymalloc_debug.txt 2>&1; echo "exit=$$?" >> $(EVID)/test_pymalloc_debug.txt
	$(PY) leak_check.py 2>&1 | tee $(EVID)/leak_check.txt
	$(PY) benchmark.py 2>&1 | tee $(EVID)/benchmark.txt
	$(PY) -c "import sensor_processor as s; help(s)" > $(EVID)/module_help.txt

clean:
	rm -rf build *.so __pycache__ *.egg-info
