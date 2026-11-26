# Project 3 - Python C Extension `sensor_processor`

## Purpose
A CPython extension module written in C that does sensor-data analysis much
faster than equivalent pure-Python code. It provides five functions:

| Function | Returns | Example |
|----------|---------|---------|
| `filter_readings(data, minimum, maximum)` | `list[float]` of readings in `[minimum, maximum]` (inclusive) | `filter_readings([10.5,25.0,110.0,35.5],20.0,40.0)` → `[25.0, 35.5]` |
| `count_outliers(data, minimum, maximum)` | `int`, the number of readings outside the range | same data → `2` |
| `moving_average(data, window)` | `list[float]` of length `n-window+1` | `moving_average([10.0,20.0,30.0,40.0],2)` → `[15.0, 25.0, 35.0]` |
| `maximum_difference(data)` | `float`, max − min | `maximum_difference([10,25,40,15])` → `30.0` |
| `sensor_summary(data)` | `dict` | `sensor_summary([10,20,30,40])` → `{'samples': 4, 'minimum': 10.0, 'maximum': 40.0, 'average': 25.0, 'above_average': 2}` |

## Requirements
Linux, Python 3.8+ with development headers (`python3-dev`, which provides
`Python.h`), `setuptools`, and gcc. Tested on Python 3.12 (Ubuntu 24.04
x86-64) and 3.11 (Debian 12).

## Files
| File | Description |
|------|-------------|
| `sensor_processor.c` | the extension module (commented: API usage, references, formulas, complexity) |
| `setup.py` | setuptools build script (`-O2 -Wall -Wextra`) |
| `test_sensor_processor.py` | demonstration and 24 unit tests |
| `benchmark.py` | C vs pure Python on 1,000,000 floats |
| `leak_check.py` | reference-leak check (RSS stays flat over 200k calls) |
| `Makefile` | `make`, `make test`, `make evidence`, `make clean` |

## Build
```bash
python3 setup.py build_ext --inplace     # creates sensor_processor.cpython-*.so here
# alternatively install it into the current environment:
pip install .
```

## Run
```bash
python3 test_sensor_processor.py         # demo output + unit tests -> "ALL TESTS PASSED"
python3 -X dev test_sensor_processor.py  # same, with CPython debug checks enabled
python3 benchmark.py                     # performance comparison
python3 leak_check.py                    # memory/refcount leak check
```
Interactive use:
```python
>>> import sensor_processor as sp
>>> sp.filter_readings([10.5, 25.0, 110.0, 35.5], 20.0, 40.0)
[25.0, 35.5]
>>> sp.sensor_summary((10.5, 25.0, 110.0, 35.5))      # tuples work too
{'samples': 4, 'minimum': 10.5, 'maximum': 110.0, 'average': 45.25, 'above_average': 1}
>>> help(sp.moving_average)                          # docstrings from PyMethodDef
```

## Input rules and errors
| Situation | Behaviour |
|-----------|-----------|
| `data` is a `list` or `tuple` | accepted |
| `data` is anything else (`str`, `dict`, `None`, `set`, `bytes`, int ...) | `TypeError: data must be a list or tuple of numbers, not str` |
| element is `int` or `float` | converted to C `double` |
| element is `bool` | accepted as a number (`True`=1.0, `False`=0.0), since `bool` is a subclass of `int` |
| element is `str`, `None`, `list`, `complex` ... | `TypeError: element 1 must be int or float, not str` |
| element or range bound is NaN | `ValueError` (NaN compares false with everything, so the results would be meaningless) |
| `±inf` | accepted as an ordinary extreme value |
| `minimum > maximum` | `ValueError: minimum (50) must not be greater than maximum (10)` |
| `minimum`/`maximum` not numeric | `TypeError` (from `PyArg_ParseTuple` format `"Odd"`) |
| `window` not an `int` (for example `2.0`, `"2"`) | `TypeError: window must be an int, not float` |
| `window <= 0` or `window > len(data)` | `ValueError` |
| empty data: `filter_readings` / `count_outliers` | `[]` / `0` |
| empty data: `moving_average` | `ValueError` (window > length) |
| empty data: `maximum_difference` / `sensor_summary` | `ValueError: empty dataset` |
| wrong number of arguments | `TypeError` |

## Implementation notes
**Object access and conversion.** Each function parses its arguments with
`PyArg_ParseTuple` (`"Odd"`, `"OO"` or `"O"`), checks
`PyList_Check || PyTuple_Check`, and reads the elements with
`PySequence_Fast_GET_ITEM`, which is `PyList_GET_ITEM` or
`PyTuple_GET_ITEM`: a fast macro that returns a **borrowed** reference.
Exact floats take the fast path `PyFloat_AS_DOUBLE`, ints use
`PyLong_AsDouble`, and each error is checked with `PyErr_Occurred()`.

**Reference counting and memory.**
* Borrowed item references are never `Py_DECREF`'d. Around conversions that
  could run Python code (int or float subclasses) the item is temporarily
  `Py_INCREF`'d, so a `__float__` that mutates the list cannot free it while
  it is in use. The list size is re-read on every iteration for the same
  reason.
* `moving_average` pre-sizes its result with `PyList_New(n-w+1)` and fills it
  with `PyList_SET_ITEM`, which **steals** the new float reference.
  `filter_readings` cannot know its size in advance, so it uses
  `PyList_New(0)` + `PyList_Append` followed by `Py_DECREF(item)`, because
  `Append` does not steal.
* `sensor_summary` builds its dict with `Py_BuildValue("{s:n,s:d,s:d,s:d,s:n}")`.
* Every error path releases what was created (`Py_DECREF(result); return
  NULL`). No `malloc` is used: no temporary C arrays are needed.
* `leak_check.py` calls every function, on both success and error paths,
  200,000 times. RSS growth stays under 1 MB (a leak of one float per call
  would be several MB). The tests also pass under `PYTHONMALLOC=debug` and
  `-X dev`.

**Formulas and complexity.**
| Function | Formula | Time | Extra space |
|----------|---------|------|-------------|
| `filter_readings` | keep `x` with `min ≤ x ≤ max` | O(n) | O(k), k kept |
| `count_outliers` | `#{x < min or x > max}` | O(n) | O(1) |
| `moving_average` | `MA_i = (1/w)·Σ_{j=i}^{i+w-1} x_j`, using `S_{i+1} = S_i + x_{i+w} − x_i` | **O(n)** (naive O(n·w)) | O(n−w+1) |
| `maximum_difference` | `max(x) − min(x)` in one pass | O(n) | O(1) |
| `sensor_summary` | `mean = Σx / n`; `above_average = #{x > mean}` (strict) | O(n), two passes | O(1) |

**Numerical accuracy.** All arithmetic is IEEE-754 `double`. A sliding
window updated by repeated add/subtract accumulates rounding error ("drift"),
especially with large offsets. Both `moving_average` and the mean in
`sensor_summary` therefore use **Neumaier compensated summation**: a second
variable collects the low-order bits lost in each addition, which keeps the
error near one ulp of the window sum regardless of `n`. The unit test
`test_moving_average_drift` (200,000 values near 1e9 with 1e-3 variations)
checks this. The extra cost is a few flops per element, which is negligible
next to the Python-object access.

## Performance
`python3 benchmark.py` compares each function with a pure-Python version of
the same algorithm on 1,000,000 floats (`evidence/p3/benchmark.txt`, Ubuntu
24.04, Python 3.12, Xeon Platinum 8573C):

```
function                   C ext (ms)  Python (ms)   speed-up
filter_readings                 14.53        40.78       2.8x
count_outliers                   3.27        34.78      10.7x
moving_average(w=50)            35.10       106.20       3.0x
maximum_difference               3.33        20.58       6.2x
sensor_summary                   7.35        58.49       8.0x

moving_average on 20,000 floats, w=50: C O(n) 0.41 ms vs naive Python O(n*w) 13.10 ms -> 31.8x
```
Two micro-optimisations helped. `filter_readings` returns the *same*
(immutable) float objects instead of allocating copies (`Py_INCREF`, no
`PyFloat_FromDouble`), and `count_outliers` counts without branches
(`outliers += (v < lo) | (v > hi)`). On an earlier run without them the
speed-ups were 1.6× and 2.8×. `moving_average` gains least because it must
allocate one new float per output element, and that allocation dominates.

The C version is faster because:
* there is no bytecode dispatch per element: the loop is compiled machine
  code;
* there is no per-element boxing or unboxing of intermediate results
  (`count_outliers`, `maximum_difference` and `sensor_summary` create no
  Python objects in the loop at all);
* values are compared and summed in registers as C `double`s;
* `moving_average` is O(n) and allocates its result list once.

Honest caveat: the input is still a Python list of boxed `float` objects, so
the C code must still chase a pointer per element. Accepting a
buffer-protocol object (`array('d')`, NumPy array) would let the hot loop
run over contiguous doubles and be faster still. That is a possible future
improvement.

## Troubleshooting
* `fatal error: Python.h: No such file or directory`: install `python3-dev`.
* `ModuleNotFoundError: sensor_processor`: run `build_ext --inplace` in this
  directory, or `pip install .`.
* `error: invalid command 'build_ext'` or no setuptools: `pip install setuptools`.
