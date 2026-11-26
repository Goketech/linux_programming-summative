#!/usr/bin/env python3
"""leak_check.py - verify reference counting: call every function (success
AND error paths) many times and check that the process RSS does not grow.
A single leaked reference per call would leak tens of MB here."""
import gc
import sys

import sensor_processor as sp

ITER = 200_000


def rss_kb():
    with open("/proc/self/statm") as f:
        pages = int(f.read().split()[1])
    import resource
    return pages * resource.getpagesize() // 1024


DATA = [10.5, 25.0, 110.0, 35.5, 18.0, 22.0, 40.0, 3.0]
TUP = tuple(DATA)


def ok_calls():
    sp.filter_readings(DATA, 20.0, 40.0)
    sp.count_outliers(TUP, 20.0, 40.0)
    sp.moving_average(DATA, 3)
    sp.maximum_difference(TUP)
    sp.sensor_summary(DATA)


def error_calls():
    for fn in (lambda: sp.filter_readings([1.0, 2.0, "x"], 0, 5),     # fails mid-list
               lambda: sp.moving_average([1.0, 2.0, 3.0, None], 2),   # fails after alloc
               lambda: sp.sensor_summary("abc"),
               lambda: sp.count_outliers([1], 5, 1),
               lambda: sp.maximum_difference([])):
        try:
            fn()
        except (TypeError, ValueError):
            pass


def measure(label, fn):
    for _ in range(20_000):        # warm-up: let allocator pools settle
        fn()
    gc.collect()
    before = rss_kb()
    refs_before = sys.gettotalrefcount() if hasattr(sys, "gettotalrefcount") else None
    for _ in range(ITER):
        fn()
    gc.collect()
    after = rss_kb()
    growth = after - before
    status = "OK (no leak)" if growth < 1024 else "POSSIBLE LEAK"
    print(f"{label:28s} {ITER:,} iterations  RSS before={before} KB after={after} KB "
          f"growth={growth} KB  -> {status}")
    if refs_before is not None:
        print("   total refcount delta:", sys.gettotalrefcount() - refs_before)
    return growth < 1024


if __name__ == "__main__":
    a = measure("successful calls (5 fns)", ok_calls)
    b = measure("error paths (5 fns)", error_calls)
    print("LEAK CHECK PASSED" if a and b else "LEAK CHECK FAILED")
    sys.exit(0 if a and b else 1)
