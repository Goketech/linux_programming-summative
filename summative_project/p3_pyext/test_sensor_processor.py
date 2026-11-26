#!/usr/bin/env python3
"""test_sensor_processor.py - demonstration + unit tests for sensor_processor.

Run:  python3 test_sensor_processor.py      (after build_ext --inplace)
"""
import math
import sys
import unittest

import sensor_processor as sp

SPEC = [10.5, 25.0, 110.0, 35.5]


def demo():
    print("sensor_processor", sp.__version__, "loaded from", sp.__file__)
    print("\n--- Demonstration with the specification examples ---")
    print("filter_readings([10.5, 25.0, 110.0, 35.5], 20.0, 40.0) =",
          sp.filter_readings(SPEC, 20.0, 40.0))
    print("count_outliers([10.5, 25.0, 110.0, 35.5], 20.0, 40.0)  =",
          sp.count_outliers(SPEC, 20.0, 40.0))
    print("moving_average([10.0, 20.0, 30.0, 40.0], 2)           =",
          sp.moving_average([10.0, 20.0, 30.0, 40.0], 2))
    print("maximum_difference([10, 25, 40, 15])                  =",
          sp.maximum_difference([10, 25, 40, 15]))
    print("sensor_summary([10, 20, 30, 40])                      =",
          sp.sensor_summary([10, 20, 30, 40]))
    print("sensor_summary((10.5, 25.0, 110.0, 35.5))  [tuple]    =",
          sp.sensor_summary((10.5, 25.0, 110.0, 35.5)))

    print("\n--- Invalid input handling ---")
    bad_calls = [
        ("filter_readings('abc', 0, 10)", lambda: sp.filter_readings("abc", 0, 10)),
        ("count_outliers({'a': 1}, 0, 10)", lambda: sp.count_outliers({"a": 1}, 0, 10)),
        ("sensor_summary(None)", lambda: sp.sensor_summary(None)),
        ("filter_readings([1, 'x', 3], 0, 10)", lambda: sp.filter_readings([1, "x", 3], 0, 10)),
        ("filter_readings([1, 2], 50, 10)", lambda: sp.filter_readings([1, 2], 50, 10)),
        ("moving_average([1, 2, 3], 0)", lambda: sp.moving_average([1, 2, 3], 0)),
        ("moving_average([1, 2, 3], 5)", lambda: sp.moving_average([1, 2, 3], 5)),
        ("moving_average([1, 2, 3], 2.0)", lambda: sp.moving_average([1, 2, 3], 2.0)),
        ("maximum_difference([])", lambda: sp.maximum_difference([])),
        ("sensor_summary([])", lambda: sp.sensor_summary([])),
        ("count_outliers([1, float('nan')], 0, 5)",
         lambda: sp.count_outliers([1, float("nan")], 0, 5)),
    ]
    for text, fn in bad_calls:
        try:
            fn()
            print(f"{text:44s} -> NO ERROR (unexpected!)")
        except (TypeError, ValueError) as exc:
            print(f"{text:44s} -> {type(exc).__name__}: {exc}")

    print("\n--- Empty input ---")
    print("filter_readings([], 0, 10) =", sp.filter_readings([], 0, 10))
    print("count_outliers([], 0, 10)  =", sp.count_outliers([], 0, 10))


class SpecExamples(unittest.TestCase):
    def test_filter(self):
        self.assertEqual(sp.filter_readings(SPEC, 20.0, 40.0), [25.0, 35.5])

    def test_count(self):
        self.assertEqual(sp.count_outliers(SPEC, 20.0, 40.0), 2)

    def test_moving_average(self):
        self.assertEqual(sp.moving_average([10.0, 20.0, 30.0, 40.0], 2), [15.0, 25.0, 35.0])

    def test_max_diff(self):
        self.assertEqual(sp.maximum_difference([10, 25, 40, 15]), 30.0)

    def test_summary(self):
        self.assertEqual(sp.sensor_summary([10, 20, 30, 40]),
                         {"samples": 4, "minimum": 10.0, "maximum": 40.0,
                          "average": 25.0, "above_average": 2})


class Behaviour(unittest.TestCase):
    def test_tuple_input(self):
        self.assertEqual(sp.filter_readings(tuple(SPEC), 20, 40), [25.0, 35.5])
        self.assertEqual(sp.moving_average((1, 2, 3), 3), [2.0])

    def test_int_elements_return_floats(self):
        out = sp.filter_readings([1, 2, 3], 2, 3)
        self.assertEqual(out, [2.0, 3.0])
        self.assertTrue(all(type(x) is float for x in out))

    def test_inclusive_bounds(self):
        self.assertEqual(sp.filter_readings([20.0, 40.0, 19.99, 40.01], 20, 40), [20.0, 40.0])
        self.assertEqual(sp.count_outliers([20.0, 40.0, 19.99, 40.01], 20, 40), 2)

    def test_negative_numbers(self):
        self.assertEqual(sp.maximum_difference([-5, -1, -10]), 9.0)
        self.assertEqual(sp.filter_readings([-5, 0, 5], -5, 0), [-5.0, 0.0])
        s = sp.sensor_summary([-3, -1, 1, 3])
        self.assertEqual((s["average"], s["above_average"]), (0.0, 2))

    def test_single_element(self):
        self.assertEqual(sp.maximum_difference([7]), 0.0)
        self.assertEqual(sp.moving_average([7], 1), [7.0])
        self.assertEqual(sp.sensor_summary([7]),
                         {"samples": 1, "minimum": 7.0, "maximum": 7.0,
                          "average": 7.0, "above_average": 0})

    def test_window_equals_length_and_one(self):
        self.assertEqual(sp.moving_average([1, 2, 3, 4], 4), [2.5])
        self.assertEqual(sp.moving_average([1, 2, 3], 1), [1.0, 2.0, 3.0])

    def test_above_average_is_strict(self):
        self.assertEqual(sp.sensor_summary([5, 5, 5])["above_average"], 0)

    def test_empty(self):
        self.assertEqual(sp.filter_readings([], 0, 1), [])
        self.assertEqual(sp.count_outliers([], 0, 1), 0)
        for fn in (sp.maximum_difference, sp.sensor_summary):
            with self.assertRaisesRegex(ValueError, "empty dataset"):
                fn([])
        with self.assertRaises(ValueError):
            sp.moving_average([], 1)

    def test_bool_accepted_as_number(self):
        self.assertEqual(sp.filter_readings([True, False, 2], 0, 1), [1.0, 0.0])

    def test_infinity_allowed(self):
        self.assertEqual(sp.maximum_difference([0.0, math.inf]), math.inf)

    def test_input_not_modified(self):
        data = [3.0, 1.0, 2.0]
        sp.filter_readings(data, 0, 10)
        sp.sensor_summary(data)
        self.assertEqual(data, [3.0, 1.0, 2.0])

    def test_against_python_reference(self):
        import random
        rnd = random.Random(42)
        data = [rnd.uniform(-1000, 1000) for _ in range(5000)]
        self.assertEqual(sp.filter_readings(data, -100, 100),
                         [x for x in data if -100 <= x <= 100])
        self.assertEqual(sp.count_outliers(data, -100, 100),
                         sum(1 for x in data if x < -100 or x > 100))
        w = 17
        ref = [math.fsum(data[i:i + w]) / w for i in range(len(data) - w + 1)]
        got = sp.moving_average(data, w)
        self.assertEqual(len(got), len(ref))
        self.assertTrue(all(abs(a - b) <= 1e-9 for a, b in zip(got, ref)))
        self.assertEqual(sp.maximum_difference(data), max(data) - min(data))
        s = sp.sensor_summary(data)
        mean = math.fsum(data) / len(data)
        self.assertAlmostEqual(s["average"], mean, places=12)
        self.assertEqual(s["above_average"], sum(1 for x in data if x > mean))

    def test_moving_average_drift(self):
        # Large offset + tiny signal: naive add/subtract running sums drift.
        data = [1e9 + (i % 3) * 1e-3 for i in range(200000)]
        got = sp.moving_average(data, 3)
        exact = (1e9 * 3 + 3e-3) / 3
        self.assertLess(max(abs(g - exact) for g in got), 1e-6)


class InvalidInput(unittest.TestCase):
    def test_non_sequence_types(self):
        for bad in ("abc", {"a": 1}, None, 42, {1, 2}, b"\x01\x02"):
            for fn in (lambda d: sp.filter_readings(d, 0, 1),
                       lambda d: sp.count_outliers(d, 0, 1),
                       lambda d: sp.moving_average(d, 1),
                       sp.maximum_difference, sp.sensor_summary):
                with self.assertRaises(TypeError):
                    fn(bad)

    def test_non_numeric_elements(self):
        for bad in ([1, "x"], [None], [1, [2]], [1 + 2j]):
            with self.assertRaises(TypeError):
                sp.sensor_summary(bad)
            with self.assertRaises(TypeError):
                sp.filter_readings(bad, 0, 10)

    def test_bad_range(self):
        with self.assertRaises(ValueError):
            sp.filter_readings([1], 5, 1)
        with self.assertRaises(ValueError):
            sp.count_outliers([1], 5, 1)
        with self.assertRaises(TypeError):
            sp.filter_readings([1], "a", 1)
        with self.assertRaises(ValueError):
            sp.filter_readings([1], math.nan, 1)

    def test_bad_window(self):
        with self.assertRaises(ValueError):
            sp.moving_average([1, 2], 0)
        with self.assertRaises(ValueError):
            sp.moving_average([1, 2], -1)
        with self.assertRaises(ValueError):
            sp.moving_average([1, 2], 3)
        with self.assertRaises(TypeError):
            sp.moving_average([1, 2], 1.0)
        with self.assertRaises(TypeError):
            sp.moving_average([1, 2], "2")

    def test_nan_rejected(self):
        with self.assertRaises(ValueError):
            sp.sensor_summary([1.0, math.nan])

    def test_wrong_argument_count(self):
        with self.assertRaises(TypeError):
            sp.filter_readings([1, 2])
        with self.assertRaises(TypeError):
            sp.sensor_summary()


if __name__ == "__main__":
    demo()
    print("\n--- Unit tests ---")
    result = unittest.main(argv=[sys.argv[0], "-v"], exit=False).result
    if result.wasSuccessful():
        print(f"\nALL TESTS PASSED ({result.testsRun} tests)")
        sys.exit(0)
    print("\nSOME TESTS FAILED")
    sys.exit(1)
