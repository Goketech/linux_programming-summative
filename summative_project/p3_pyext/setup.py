"""Build script for the sensor_processor C extension.

    python3 setup.py build_ext --inplace     # builds sensor_processor*.so here
    pip install .                            # or install into the environment
"""
from setuptools import setup, Extension

sensor_module = Extension(
    "sensor_processor",
    sources=["sensor_processor.c"],
    extra_compile_args=["-O2", "-Wall", "-Wextra"],
)

setup(
    name="sensor_processor",
    version="1.0.0",
    description="High-performance sensor data processing (Python C extension)",
    ext_modules=[sensor_module],
)
