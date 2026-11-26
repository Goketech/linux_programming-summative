/*
 * sensor_processor.c - Python C extension for sensor data analysis
 * Linux Programming Summative, Project 3
 *
 * Functions (all take a list or tuple of numbers):
 *   filter_readings(data, minimum, maximum) -> list[float]
 *   count_outliers(data, minimum, maximum)  -> int
 *   moving_average(data, window)            -> list[float]
 *   maximum_difference(data)                -> float
 *   sensor_summary(data)                    -> dict
 *
 * Input rules (enforced identically by every function)
 *   - data must be a list or a tuple            -> otherwise TypeError
 *   - every element must be int, float or bool  -> otherwise TypeError
 *     (bool is an int subclass in Python: True == 1.0, False == 0.0)
 *   - NaN is rejected in data and in ranges     -> ValueError
 *     (NaN compares false with everything, so min/max/filter would be
 *      meaningless). +/-inf is accepted as an ordinary extreme value.
 *   - minimum > maximum                         -> ValueError
 *   - window must be an int, 1 <= window <= len -> TypeError / ValueError
 *   - empty data: filter -> [], count -> 0, maximum_difference and
 *     sensor_summary -> ValueError("empty dataset"),
 *     moving_average -> ValueError (window > length)
 *
 * Reference counting conventions used below
 *   - PyList_GET_ITEM / PyTuple_GET_ITEM (via PySequence_Fast_GET_ITEM)
 *     return BORROWED references: we must not Py_DECREF them.
 *   - Before calling PyFloat_AsDouble on an object that is not an exact
 *     float we Py_INCREF it, because __float__ / __index__ may run arbitrary
 *     Python code that could remove the item from the list and free it.
 *   - PyFloat_FromDouble returns a NEW reference. PyList_SET_ITEM *steals*
 *     it (no DECREF needed); PyList_Append does NOT steal (we DECREF).
 *   - On every error path all objects we created are released before
 *     returning NULL, so a failing call never leaks.
 */
#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include <math.h>

/* ------------------------------------------------------------------ */
/* Helpers                                                              */
/* ------------------------------------------------------------------ */

/* Ensure obj is a list or tuple. Returns 0 on success, -1 with TypeError. */
static int check_sequence(PyObject *obj)
{
    if (!PyList_Check(obj) && !PyTuple_Check(obj)) {
        PyErr_Format(PyExc_TypeError,
                     "data must be a list or tuple of numbers, not %.100s",
                     Py_TYPE(obj)->tp_name);
        return -1;
    }
    return 0;
}

/* Convert seq[i] to a C double. Works for list and tuple (the
 * PySequence_Fast_* macros dispatch on the concrete type). Returns 0 on
 * success, -1 with an exception set. */
static int item_as_double(PyObject *seq, Py_ssize_t i, double *out)
{
    PyObject *item = PySequence_Fast_GET_ITEM(seq, i);   /* borrowed */
    double v;

    if (PyFloat_CheckExact(item)) {
        v = PyFloat_AS_DOUBLE(item);           /* fast path: no Python code */
    } else if (PyLong_Check(item)) {           /* int and bool              */
        Py_INCREF(item);                       /* keep alive during the call */
        v = PyLong_AsDouble(item);
        Py_DECREF(item);
        if (v == -1.0 && PyErr_Occurred())     /* e.g. int too large        */
            return -1;
    } else if (PyFloat_Check(item)) {          /* float subclass            */
        Py_INCREF(item);
        v = PyFloat_AsDouble(item);
        Py_DECREF(item);
        if (v == -1.0 && PyErr_Occurred())
            return -1;
    } else {
        PyErr_Format(PyExc_TypeError,
                     "element %zd must be int or float, not %.100s",
                     i, Py_TYPE(item)->tp_name);
        return -1;
    }
    if (isnan(v)) {
        PyErr_Format(PyExc_ValueError, "element %zd is NaN", i);
        return -1;
    }
    *out = v;
    return 0;
}

/* Validate an inclusive [minimum, maximum] range. */
static int check_range(double minimum, double maximum)
{
    if (isnan(minimum) || isnan(maximum)) {
        PyErr_SetString(PyExc_ValueError, "minimum and maximum must not be NaN");
        return -1;
    }
    if (minimum > maximum) {
        char msg[160];      /* PyErr_Format has no %g, so format in C first */
        snprintf(msg, sizeof msg, "minimum (%g) must not be greater than maximum (%g)",
                 minimum, maximum);
        PyErr_SetString(PyExc_ValueError, msg);
        return -1;
    }
    return 0;
}

/* Neumaier (improved Kahan) compensated summation step.
 * Plain "sum += x" loses the low-order bits of x when |sum| >> |x|; the
 * compensation term accumulates those lost bits so that sum + comp is
 * accurate to ~1 ulp independent of n. Cost: a few extra flops/element. */
static inline void neumaier_add(double *sum, double *comp, double x)
{
    double t = *sum + x;
    if (fabs(*sum) >= fabs(x))
        *comp += (*sum - t) + x;
    else
        *comp += (x - t) + *sum;
    *sum = t;
}

/* ------------------------------------------------------------------ */
/* 1. filter_readings(data, minimum, maximum)                           */
/*    Returns the readings r with minimum <= r <= maximum, as floats,   */
/*    in their original order.                                          */
/*    Time O(n), extra space O(k) where k = number of kept readings.   */
/* ------------------------------------------------------------------ */
static PyObject *filter_readings(PyObject *self, PyObject *args)
{
    PyObject *data;
    double minimum, maximum;
    (void)self;

    if (!PyArg_ParseTuple(args, "Odd:filter_readings", &data, &minimum, &maximum))
        return NULL;
    if (check_sequence(data) < 0 || check_range(minimum, maximum) < 0)
        return NULL;

    PyObject *result = PyList_New(0);               /* new reference */
    if (result == NULL)
        return NULL;

    /* Size is re-read every iteration: a list can shrink if an element's
     * __float__ mutates it; tuples are immutable. */
    for (Py_ssize_t i = 0; i < PySequence_Fast_GET_SIZE(data); i++) {
        double v;
        if (item_as_double(data, i, &v) < 0)
            goto error;
        if (v >= minimum && v <= maximum) {
            /* Floats are immutable, so an exact float can be shared: take a
             * new reference to the SAME object instead of allocating a copy
             * (saves one allocation per kept element). ints/bools are
             * converted, because the result must contain floats. */
            PyObject *item = PySequence_Fast_GET_ITEM(data, i);   /* borrowed */
            PyObject *f;
            if (PyFloat_CheckExact(item)) {
                Py_INCREF(item);                    /* borrowed -> owned  */
                f = item;
            } else {
                f = PyFloat_FromDouble(v);          /* new reference      */
                if (f == NULL)
                    goto error;
            }
            int rc = PyList_Append(result, f);      /* Append INCREFs f ... */
            Py_DECREF(f);                           /* ... so drop ours     */
            if (rc < 0)
                goto error;
        }
    }
    return result;

error:
    Py_DECREF(result);                              /* frees the partial list */
    return NULL;
}

/* ------------------------------------------------------------------ */
/* 2. count_outliers(data, minimum, maximum)                            */
/*    Number of readings r with r < minimum or r > maximum.             */
/*    Time O(n), extra space O(1) - no Python objects are created.      */
/* ------------------------------------------------------------------ */
static PyObject *count_outliers(PyObject *self, PyObject *args)
{
    PyObject *data;
    double minimum, maximum;
    Py_ssize_t outliers = 0;
    (void)self;

    if (!PyArg_ParseTuple(args, "Odd:count_outliers", &data, &minimum, &maximum))
        return NULL;
    if (check_sequence(data) < 0 || check_range(minimum, maximum) < 0)
        return NULL;

    for (Py_ssize_t i = 0; i < PySequence_Fast_GET_SIZE(data); i++) {
        double v;
        if (item_as_double(data, i, &v) < 0)
            return NULL;
        /* branch-free: the comparison results (0/1) are added directly,
         * avoiding branch mispredictions on unsorted data */
        outliers += (Py_ssize_t)((v < minimum) | (v > maximum));
    }
    return PyLong_FromSsize_t(outliers);            /* new reference */
}

/* ------------------------------------------------------------------ */
/* 3. moving_average(data, window)                                      */
/*    MA_i = (1/w) * sum_{j=i}^{i+w-1} x_j ,  i = 0 .. n-w              */
/*    Output length n - w + 1.                                          */
/*    Sliding window: S_{i+1} = S_i + x_{i+w} - x_i, so each step costs */
/*    O(1) -> total O(n) instead of the naive O(n*w).                   */
/*    Extra space O(n - w + 1) for the result list only.                */
/*                                                                      */
/*    Accuracy: repeatedly adding and subtracting makes rounding errors */
/*    accumulate ("drift"), which matters for long series or values of  */
/*    very different magnitude. We keep the running sum with Neumaier   */
/*    compensated summation, so the error stays ~1 ulp of the window    */
/*    sum instead of growing with n. The outgoing element x_i is        */
/*    re-read from the sequence (O(1)), avoiding a temporary C array.   */
/* ------------------------------------------------------------------ */
static PyObject *moving_average(PyObject *self, PyObject *args)
{
    PyObject *data, *window_obj;
    (void)self;

    if (!PyArg_ParseTuple(args, "OO:moving_average", &data, &window_obj))
        return NULL;
    if (check_sequence(data) < 0)
        return NULL;
    /* window must be a real integer: reject 2.0 explicitly (TypeError) */
    if (!PyLong_Check(window_obj)) {
        PyErr_Format(PyExc_TypeError, "window must be an int, not %.100s",
                     Py_TYPE(window_obj)->tp_name);
        return NULL;
    }
    Py_ssize_t window = PyLong_AsSsize_t(window_obj);
    if (window == -1 && PyErr_Occurred())
        return NULL;

    Py_ssize_t n = PySequence_Fast_GET_SIZE(data);
    if (window <= 0) {
        PyErr_Format(PyExc_ValueError, "window must be >= 1 (got %zd)", window);
        return NULL;
    }
    if (window > n) {
        PyErr_Format(PyExc_ValueError,
                     "window (%zd) must not be larger than the number of readings (%zd)",
                     window, n);
        return NULL;
    }

    Py_ssize_t out_len = n - window + 1;
    PyObject *result = PyList_New(out_len);         /* pre-sized, slots NULL */
    if (result == NULL)
        return NULL;

    double sum = 0.0, comp = 0.0, v, old;
    for (Py_ssize_t i = 0; i < window; i++) {       /* first window: O(w) */
        if (item_as_double(data, i, &v) < 0)
            goto error;
        neumaier_add(&sum, &comp, v);
    }
    for (Py_ssize_t i = 0; i < out_len; i++) {
        PyObject *f = PyFloat_FromDouble((sum + comp) / (double)window);
        if (f == NULL)
            goto error;
        PyList_SET_ITEM(result, i, f);              /* steals f */
        if (i + window < n) {                       /* slide: O(1) */
            if (PySequence_Fast_GET_SIZE(data) != n) {
                PyErr_SetString(PyExc_RuntimeError, "data changed size during iteration");
                goto error;
            }
            if (item_as_double(data, i + window, &v) < 0 ||
                item_as_double(data, i, &old) < 0)
                goto error;
            neumaier_add(&sum, &comp, v);
            neumaier_add(&sum, &comp, -old);
        }
    }
    return result;

error:
    /* Unfilled slots are NULL; list deallocation uses Py_XDECREF, so
     * releasing a partially-filled list is safe. */
    Py_DECREF(result);
    return NULL;
}

/* ------------------------------------------------------------------ */
/* 4. maximum_difference(data)                                          */
/*    range = max(x) - min(x), found in a single pass.                  */
/*    Time O(n), extra space O(1).                                      */
/* ------------------------------------------------------------------ */
static PyObject *maximum_difference(PyObject *self, PyObject *args)
{
    PyObject *data;
    (void)self;

    if (!PyArg_ParseTuple(args, "O:maximum_difference", &data))
        return NULL;
    if (check_sequence(data) < 0)
        return NULL;
    Py_ssize_t n = PySequence_Fast_GET_SIZE(data);
    if (n == 0) {
        PyErr_SetString(PyExc_ValueError, "empty dataset");
        return NULL;
    }

    double lo, hi, v;
    if (item_as_double(data, 0, &lo) < 0)
        return NULL;
    hi = lo;
    for (Py_ssize_t i = 1; i < PySequence_Fast_GET_SIZE(data); i++) {
        if (item_as_double(data, i, &v) < 0)
            return NULL;
        if (v < lo) lo = v;
        if (v > hi) hi = v;
    }
    return PyFloat_FromDouble(hi - lo);
}

/* ------------------------------------------------------------------ */
/* 5. sensor_summary(data)                                              */
/*    {"samples": n, "minimum": min, "maximum": max,                    */
/*     "average": mean = (sum x)/n, "above_average": #{x > mean}}       */
/*    Two passes: pass 1 computes n/min/max/sum (compensated), pass 2   */
/*    counts readings STRICTLY greater than the mean (it cannot be done */
/*    in one pass because the mean is unknown until the end).           */
/*    Time O(n) (2n element reads), extra space O(1).                   */
/* ------------------------------------------------------------------ */
static PyObject *sensor_summary(PyObject *self, PyObject *args)
{
    PyObject *data;
    (void)self;

    if (!PyArg_ParseTuple(args, "O:sensor_summary", &data))
        return NULL;
    if (check_sequence(data) < 0)
        return NULL;
    Py_ssize_t n = PySequence_Fast_GET_SIZE(data);
    if (n == 0) {
        PyErr_SetString(PyExc_ValueError, "empty dataset");
        return NULL;
    }

    double lo, hi, v, sum = 0.0, comp = 0.0;
    if (item_as_double(data, 0, &lo) < 0)
        return NULL;
    hi = lo;
    for (Py_ssize_t i = 0; i < n; i++) {            /* pass 1 */
        if (PySequence_Fast_GET_SIZE(data) != n) {
            PyErr_SetString(PyExc_RuntimeError, "data changed size during iteration");
            return NULL;
        }
        if (item_as_double(data, i, &v) < 0)
            return NULL;
        if (v < lo) lo = v;
        if (v > hi) hi = v;
        neumaier_add(&sum, &comp, v);
    }
    double mean = (sum + comp) / (double)n;

    Py_ssize_t above = 0;
    for (Py_ssize_t i = 0; i < n; i++) {            /* pass 2 */
        if (PySequence_Fast_GET_SIZE(data) != n) {
            PyErr_SetString(PyExc_RuntimeError, "data changed size during iteration");
            return NULL;
        }
        if (item_as_double(data, i, &v) < 0)
            return NULL;
        if (v > mean)
            above++;
    }

    /* Py_BuildValue creates the dict and all values; it owns them, so the
     * only reference we hand back is the new dict ("n" = Py_ssize_t). */
    return Py_BuildValue("{s:n,s:d,s:d,s:d,s:n}",
                         "samples", n, "minimum", lo, "maximum", hi,
                         "average", mean, "above_average", above);
}

/* ------------------------------------------------------------------ */
/* Module definition                                                    */
/* ------------------------------------------------------------------ */

static PyMethodDef SensorMethods[] = {
    {"filter_readings", filter_readings, METH_VARARGS,
     "filter_readings(data, minimum, maximum) -> list[float]\n\n"
     "Return the readings within [minimum, maximum] (inclusive), in order.\n"
     "data: list or tuple of int/float. Raises TypeError for bad types and\n"
     "ValueError if minimum > maximum or a value is NaN. O(n)."},
    {"count_outliers", count_outliers, METH_VARARGS,
     "count_outliers(data, minimum, maximum) -> int\n\n"
     "Count readings < minimum or > maximum. O(n) time, O(1) space."},
    {"moving_average", moving_average, METH_VARARGS,
     "moving_average(data, window) -> list[float]\n\n"
     "Simple moving average over a sliding window; result length is\n"
     "len(data) - window + 1. window must be an int with 1 <= window <= len(data).\n"
     "O(n) using a running (compensated) window sum."},
    {"maximum_difference", maximum_difference, METH_VARARGS,
     "maximum_difference(data) -> float\n\n"
     "Return max(data) - min(data). Raises ValueError on an empty dataset."},
    {"sensor_summary", sensor_summary, METH_VARARGS,
     "sensor_summary(data) -> dict\n\n"
     "Return {'samples', 'minimum', 'maximum', 'average', 'above_average'}.\n"
     "above_average counts readings strictly greater than the mean.\n"
     "Raises ValueError on an empty dataset."},
    {NULL, NULL, 0, NULL}
};

static struct PyModuleDef sensormodule = {
    PyModuleDef_HEAD_INIT,
    "sensor_processor",
    "High-performance sensor data processing implemented in C.\n\n"
    "Functions: filter_readings, count_outliers, moving_average,\n"
    "maximum_difference, sensor_summary. All accept a list or tuple of numbers.",
    -1,
    SensorMethods,
    NULL, NULL, NULL, NULL
};

PyMODINIT_FUNC PyInit_sensor_processor(void)
{
    PyObject *m = PyModule_Create(&sensormodule);
    if (m == NULL)
        return NULL;
    if (PyModule_AddStringConstant(m, "__version__", "1.0.0") < 0) {
        Py_DECREF(m);
        return NULL;
    }
    return m;
}
