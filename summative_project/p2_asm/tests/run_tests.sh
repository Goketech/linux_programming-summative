#!/usr/bin/env bash
# run_tests.sh - black-box tests for ./sensor. Each case runs in its own
# temporary directory containing only sensor_readings.txt, and the output is
# compared with (a) a hand-written expectation where given and (b) the
# independent Python reference implementation (tests/reference.py).
set -u
cd "$(dirname "$0")/.."
BIN="$PWD/sensor"
REF="$PWD/tests/reference.py"
PASS=0; FAIL=0
TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT

expect() {  # expect <name> <printf-format content> [expected output]
    local name=$1 content=$2 expected=${3:-}
    local d="$TMP/$name"; mkdir -p "$d"
    printf "$content" > "$d/sensor_readings.txt"
    local got ref
    got=$(cd "$d" && "$BIN"); local rc=$?
    ref=$(cd "$d" && python3 "$REF")
    echo "---- $name  (input: $(head -c 60 "$d/sensor_readings.txt" | od -An -c | tr -s ' ' | head -c 90)...)"
    echo "$got"
    local ok=1
    [ $rc -eq 0 ] || ok=0
    [ "$got" == "$ref" ] || { ok=0; echo "!! differs from Python reference:"; echo "$ref"; }
    if [ -n "$expected" ]; then
        [ "$got" == "$(printf "$expected")" ] || { ok=0; echo "!! differs from expected:"; printf "$expected\n"; }
    fi
    if [ $ok -eq 1 ]; then echo "PASS ($name)"; PASS=$((PASS+1)); else echo "FAIL ($name)"; FAIL=$((FAIL+1)); fi
}

SPEC_OUT='Total records: 6\nValid measurements: 4\nInvalid measurements: 2\nSum of valid measurements: 95\nMinimum measurement: 18\nMaximum measurement: 30'
expect 01_spec_example   "$(cat sensor_readings.txt | sed 's/%/%%/g' | awk '{printf "%s\\n", $0}')" "$SPEC_OUT"
expect 02_crlf           '22\r\n18\r\nabc\r\n30\r\n105\r\n25\r\n' "$SPEC_OUT"
expect 03_empty_lines    '\n18\n\n30\n\n' 'Total records: 5\nValid measurements: 2\nInvalid measurements: 3\nSum of valid measurements: 48\nMinimum measurement: 18\nMaximum measurement: 30'
expect 04_empty_file     '' 'Total records: 0\nValid measurements: 0\nInvalid measurements: 0\nSum of valid measurements: 0\nMinimum measurement: N/A\nMaximum measurement: N/A'
expect 05_all_invalid    'abc\n-5\n+5\n3.5\n 7\n7 \n101\n' 'Total records: 7\nValid measurements: 0\nInvalid measurements: 7\nSum of valid measurements: 0\nMinimum measurement: N/A\nMaximum measurement: N/A'
expect 06_boundaries     '0\n100\n101\n-1\n1000\n99999999999999999999\n' 'Total records: 6\nValid measurements: 2\nInvalid measurements: 4\nSum of valid measurements: 100\nMinimum measurement: 0\nMaximum measurement: 100'
expect 07_no_trailing_nl '5\n10\n15' 'Total records: 3\nValid measurements: 3\nInvalid measurements: 0\nSum of valid measurements: 30\nMinimum measurement: 5\nMaximum measurement: 15'
expect 08_leading_zeros  '007\n0100\n000\n00101\n' 'Total records: 4\nValid measurements: 3\nInvalid measurements: 1\nSum of valid measurements: 107\nMinimum measurement: 0\nMaximum measurement: 100'
expect 09_single_newline '\n' 'Total records: 1\nValid measurements: 0\nInvalid measurements: 1\nSum of valid measurements: 0\nMinimum measurement: N/A\nMaximum measurement: N/A'
expect 10_lone_cr        '1\r2\n50\r' 'Total records: 2\nValid measurements: 1\nInvalid measurements: 1\nSum of valid measurements: 50\nMinimum measurement: 50\nMaximum measurement: 50'

# 11. large file (> 4096 bytes) so records straddle read() chunk boundaries
d="$TMP/11_large_file"; mkdir -p "$d"
python3 -c "
import random; r=random.Random(7)
vals=[str(r.randint(-20,130)) if i%10 else 'bad%d'%i for i in range(5000)]
open('$d/sensor_readings.txt','w').write('\n'.join(vals)+'\n')"
got=$(cd "$d" && "$BIN"); ref=$(cd "$d" && python3 "$REF")
echo "---- 11_large_file ($(wc -c < "$d/sensor_readings.txt") bytes, 5000 lines)"; echo "$got"
if [ "$got" == "$ref" ]; then echo "PASS (11_large_file)"; PASS=$((PASS+1)); else echo "FAIL (11_large_file)"; echo "$ref"; FAIL=$((FAIL+1)); fi

# 12. missing file -> error message on stderr and exit status 1
d="$TMP/12_missing"; mkdir -p "$d"
err=$(cd "$d" && "$BIN" 2>&1 >/dev/null); rc=$?
echo "---- 12_missing_file"; echo "stderr: $err"; echo "exit status: $rc"
if [ $rc -eq 1 ] && [ "$err" == "Error: cannot open sensor_readings.txt" ]; then echo "PASS (12_missing_file)"; PASS=$((PASS+1)); else echo "FAIL (12_missing_file)"; FAIL=$((FAIL+1)); fi

# 13. read error: a directory can be opened but read() fails with EISDIR
d="$TMP/13_read_error"; mkdir -p "$d/sensor_readings.txt"
err=$(cd "$d" && "$BIN" 2>&1 >/dev/null); rc=$?
echo "---- 13_read_error (sensor_readings.txt is a directory)"; echo "stderr: $err"; echo "exit status: $rc"
if [ $rc -eq 2 ]; then echo "PASS (13_read_error)"; PASS=$((PASS+1)); else echo "FAIL (13_read_error)"; FAIL=$((FAIL+1)); fi

# 14. optional argv[1]
echo "---- 14_argv_file"; out=$("$BIN" sensor_readings.txt | head -1); echo "$out"
if [ "$out" == "Total records: 6" ]; then echo "PASS (14_argv_file)"; PASS=$((PASS+1)); else echo "FAIL (14_argv_file)"; FAIL=$((FAIL+1)); fi

echo; echo "RESULT: $PASS passed, $FAIL failed"
[ $FAIL -eq 0 ]
