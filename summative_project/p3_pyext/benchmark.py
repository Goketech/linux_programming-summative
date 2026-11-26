#!/usr/bin/env python3
"""benchmark.py - C extension vs equivalent pure-Python implementations.

Uses 1,000,000 random floats. Each function is timed with timeit
(best of 5 repeats, 1 call each) and the speed-up is printed.
"""
import platform
import random
import timeit

import sensor_processor as sp

N = 1_000_000
REPEAT = 5
rnd = random.Random(2026)
DATA = [rnd.uniform(0.0, 120.0) for _ in range(N)]
WINDOW = 50


# ---- pure-Python reference implementations (same semantics) --------------
def py_filter(data, lo, hi):
    return [float(x) for x in data if lo <= x <= hi]


def py_count(data, lo, hi):
    c = 0
    for x in data:
        if x < lo or x > hi:
            c += 1
    return c


def py_moving_average(data, w):          # same O(n) sliding-window algorithm
    s = sum(data[:w])
    out = [s / w]
    for i in range(w, len(data)):
        s += data[i] - data[i - w]
        out.append(s / w)
    return out


def py_moving_average_naive(data, w):    # O(n*w) textbook definition
    return [sum(data[i:i + w]) / w for i in range(len(data) - w + 1)]


def py_max_diff(data):
    lo = hi = data[0]
    for x in data:
        if x < lo:
            lo = x
        if x > hi:
            hi = x
    return hi - lo


def py_summary(data):
    n = len(data)
    lo = hi = data[0]
    s = 0.0
    for x in data:
        if x < lo:
            lo = x
        if x > hi:
            hi = x
        s += x
    mean = s / n
    above = 0
    for x in data:
        if x > mean:
            above += 1
    return {"samples": n, "minimum": lo, "maximum": hi, "average": mean,
            "above_average": above}


def best(fn):
    return min(timeit.repeat(fn, number=1, repeat=REPEAT))


CASES = [
    ("filter_readings", lambda: sp.filter_readings(DATA, 20.0, 80.0),
     lambda: py_filter(DATA, 20.0, 80.0)),
    ("count_outliers", lambda: sp.count_outliers(DATA, 20.0, 80.0),
     lambda: py_count(DATA, 20.0, 80.0)),
    ("moving_average(w=50)", lambda: sp.moving_average(DATA, WINDOW),
     lambda: py_moving_average(DATA, WINDOW)),
    ("maximum_difference", lambda: sp.maximum_difference(DATA),
     lambda: py_max_diff(DATA)),
    ("sensor_summary", lambda: sp.sensor_summary(DATA),
     lambda: py_summary(DATA)),
]


def main():
    print(f"Python {platform.python_version()} on {platform.machine()} "
          f"({platform.system()}), N = {N:,} floats, best of {REPEAT}")
    # correctness check before timing
    assert sp.count_outliers(DATA, 20, 80) == py_count(DATA, 20, 80)
    assert sp.filter_readings(DATA, 20, 80) == py_filter(DATA, 20, 80)
    print(f"{'function':24s} {'C ext (ms)':>12s} {'Python (ms)':>12s} {'speed-up':>10s}")
    for name, c_fn, py_fn in CASES:
        tc, tp = best(c_fn), best(py_fn)
        print(f"{name:24s} {tc * 1e3:12.2f} {tp * 1e3:12.2f} {tp / tc:9.1f}x")
    small = DATA[:20_000]
    tc = best(lambda: sp.moving_average(small, WINDOW))
    tn = min(timeit.repeat(lambda: py_moving_average_naive(small, WINDOW), number=1, repeat=3))
    print(f"\nmoving_average on 20,000 floats, w=50: C O(n) {tc * 1e3:.2f} ms vs "
          f"naive Python O(n*w) {tn * 1e3:.2f} ms -> {tn / tc:.1f}x")
    tb = best(lambda: sum(DATA))
    print(f"reference: built-in sum() over the same list: {tb * 1e3:.2f} ms")


if __name__ == "__main__":
    main()
