#!/usr/bin/env python3
"""Independent Python reference implementation of the sensor rules,
used to cross-validate the assembly program's output."""
import re
import sys

path = sys.argv[1] if len(sys.argv) > 1 else "sensor_readings.txt"
data = open(path, "rb").read()
lines = data.split(b"\n")
if data.endswith(b"\n") or data == b"":
    lines = lines[:-1]                     # no trailing empty record
valid = []
for ln in lines:
    if ln.endswith(b"\r"):
        ln = ln[:-1]                       # CRLF support
    if re.fullmatch(rb"[0-9]+", ln) and int(ln) <= 100:
        valid.append(int(ln))
print(f"Total records: {len(lines)}")
print(f"Valid measurements: {len(valid)}")
print(f"Invalid measurements: {len(lines) - len(valid)}")
print(f"Sum of valid measurements: {sum(valid)}")
print(f"Minimum measurement: {min(valid) if valid else 'N/A'}")
print(f"Maximum measurement: {max(valid) if valid else 'N/A'}")
