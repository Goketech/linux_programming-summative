#!/usr/bin/env bash
# evidence.sh - human-readable terminal transcript for the report.
cd "$(dirname "$0")/.."
run() { echo "\$ $*"; "$@"; echo "[exit status: $?]"; echo; }
echo "### Build"
run nasm -f elf64 -g -F dwarf sensor.asm -o sensor.o
run ld -o sensor sensor.o
echo "### 1. Specification-style example (valid + invalid records)"
run cat -A sensor_readings.txt
run ./sensor
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
echo "### 2. File with empty lines, CRLF endings and out-of-range values"
printf '45\r\n\r\n100\r\n101\r\nxyz\r\n\r\n0\r\n' > "$T/sensor_readings.txt"
( cd "$T" && run cat -A sensor_readings.txt && run "$OLDPWD/sensor" )
echo "### 3. Empty file"
: > "$T/sensor_readings.txt"
( cd "$T" && run "$OLDPWD/sensor" )
echo "### 4. Missing file"
rm -f "$T/sensor_readings.txt"
( cd "$T" && run "$OLDPWD/sensor" )
