#!/usr/bin/env bash
# demo.sh - automated demonstration of every Project 5 scenario.
# Starts the server on a test port, drives it with the C client and with
# tests/proto.py, and writes all logs to ../evidence/p5/.
set -u
cd "$(dirname "$0")/.."
EV=../evidence/p5
mkdir -p "$EV"
rm -f "$EV"/*.txt
PORT=${PORT:-9311}
HOST=127.0.0.1
DATA=$(mktemp -d)
OUT="$EV/scenarios.txt"
PASS=0; FAIL=0
SPID=""

h()   { echo ">> $*"; printf '\n==================== %s ====================\n' "$*" >> "$OUT"; }
cmd() { printf '$ %s\n' "$*" >> "$OUT"; "$@" >> "$OUT" 2>&1; local rc=$?; printf '[exit %d]\n' $rc >> "$OUT"; return $rc; }
check() {  # check <description> <command...>
    if "${@:2}" >/dev/null 2>&1; then PASS=$((PASS+1)); echo "PASS: $1" | tee -a "$OUT";
    else FAIL=$((FAIL+1)); echo "FAIL: $1" | tee -a "$OUT"; fi
}
wait_port() { for _ in $(seq 1 100); do (exec 3<>/dev/tcp/$HOST/$PORT) 2>/dev/null && return 0; sleep 0.1; done; return 1; }
start_server() {  # start_server <logfile> [server args]
    local log=$1; shift
    ${SERVER:-./server} "$PORT" -d "$DATA/registrations.txt" "$@" > "$log" 2>&1 &
    SPID=$!
    wait_port || { echo "server failed to start"; cat "$log"; exit 1; }
}
stop_server() { kill -INT "$SPID" 2>/dev/null; wait "$SPID" 2>/dev/null; SPID=""; }
trap '[ -n "$SPID" ] && kill "$SPID" 2>/dev/null; rm -rf "$DATA"' EXIT

echo "Project 5 demonstration - $(date)" > "$OUT"

# ------------------------------------------------------------------
start_server "$EV/server_log_scenarios.txt" -r

h "1. Successful authentication (+ 3. display events)"
cmd ./client $HOST $PORT S1001
check "S1001 authenticates" grep -q "Authentication successful. Welcome, S1001" "$OUT"

h "2. Failed authentication (unknown ID X9999)"
cmd ./client $HOST $PORT X9999
check "X9999 rejected" grep -q "Authentication failed: unknown student ID 'X9999'" "$OUT"

h "2b. Interactive session: 2 wrong IDs then a right one (limited retry = 3)"
printf '$ printf "BAD1\\nBAD2\\nS1002\\n1\\n3\\n4\\n" | ./client %s %s\n' $HOST $PORT >> "$OUT"
printf 'BAD1\nBAD2\nS1002\n1\n3\n4\n' | ./client $HOST $PORT >> "$OUT" 2>&1
h "2c. Three wrong IDs -> server closes the connection"
printf 'BAD1\nBAD2\nBAD3\n' | ./client $HOST $PORT >> "$OUT" 2>&1; echo "[exit $?]" >> "$OUT"
check "connection closed after 3 failures" grep -q "too many attempts" "$OUT"

h "2d. Commands before AUTH are refused"
cmd python3 tests/proto.py raw $HOST $PORT "LIST" "REGISTER 101" "AUTH S1002" "LIST" "QUIT"
check "NOT_AUTHENTICATED enforced" grep -q "ERR NOT_AUTHENTICATED" "$OUT"

h "4. Successful registration (S1003 -> 103 Research Conference)"
cmd ./client $HOST $PORT S1003 103
check "S1003 registered for 103" grep -q "Registration successful: S1003 registered for Research Conference" "$OUT"

h "6. Duplicate registration (S1003 -> 103 again)"
cmd ./client $HOST $PORT S1003 103
check "duplicate refused" grep -q "Registration failed - duplicate" "$OUT"

h "5. Full event: fill 102 Cybersecurity Seminar (capacity 4), then a 5th student"
for s in S1004 S1005 S1006 S1007; do ./client $HOST $PORT $s 102 | grep -E "Registration" >> "$OUT"; done
cmd ./client $HOST $PORT S1008 102
check "5th registration for 102 refused (FULL)" grep -q "event unavailable: event 102 (Cybersecurity Seminar) is full" "$OUT"

h "5b. Non-existent event"
cmd ./client $HOST $PORT S1008 999
check "unknown event refused" grep -q "invalid event: event 999 does not exist" "$OUT"

h "7. Concurrency: 12 clients connected simultaneously"
CPIDS=()
for i in $(seq 1001 1012); do
    ( printf 'S%s\n' "$i"; sleep 3; printf '3\n4\n' ) | ./client $HOST $PORT > "$DATA/conc_$i.txt" 2>&1 &
    CPIDS+=($!)
done
wait "${CPIDS[@]}"    # wait for the clients only (not the background server)
grep -h "Goodbye" "$DATA"/conc_*.txt >> "$OUT"
sleep 0.3
grep "Active clients: 1[0-2] " "$EV/server_log_scenarios.txt" | tail -3 >> "$OUT"
check "12 goodbyes" test "$(cat "$DATA"/conc_*.txt | grep -c Goodbye)" -eq 12
check "server saw >= 5 simultaneous clients" grep -qE "Active clients: ([5-9]|1[0-9]) " "$EV/server_log_scenarios.txt"

h "9. Unexpected disconnect: client killed with SIGKILL mid-session"
( printf 'S1013\n'; sleep 30 ) | ./client $HOST $PORT > "$DATA/killed.txt" 2>&1 &
sleep 1
pkill -9 -f "client $HOST $PORT$" ; sleep 0.5
echo "(client killed with kill -9)" >> "$OUT"
h "9b. Client that connects and closes without sending anything"
cmd python3 -c "import socket; s=socket.create_connection(('$HOST',$PORT)); s.close()"
sleep 0.3
h "9c. Server still serving after the disconnects"
cmd ./client $HOST $PORT S1013 101
check "server logged the unexpected disconnect" grep -q "unexpected disconnect" "$EV/server_log_scenarios.txt"
check "server still serves after disconnects" grep -q "Registration successful: S1013" "$OUT"

h "Graceful shutdown (SIGINT) with a client still connected"
( printf 'S1014\n'; sleep 10 ) | ./client $HOST $PORT > "$DATA/shutdown_client.txt" 2>&1 &
sleep 1
stop_server
sleep 0.5
cat "$DATA/shutdown_client.txt" >> "$OUT"
check "final table printed on shutdown" grep -q "Final registration table" "$EV/server_log_scenarios.txt"
check "server stopped cleanly" grep -q "Server stopped cleanly" "$EV/server_log_scenarios.txt"

# ------------------------------------------------------------------
h "Persistence: restart WITHOUT -r, registrations are restored"
cmd cat "$DATA/registrations.txt"
start_server "$EV/server_log_persistence.txt"
cmd ./client $HOST $PORT S1015
stop_server
cat "$EV/server_log_persistence.txt" >> "$OUT"
check "registrations restored after restart" grep -q "Restored 6 registrations" "$EV/server_log_persistence.txt"

# ------------------------------------------------------------------
h "Idle timeout (server started with -t 2)"
start_server "$EV/server_log_idle.txt" -r -t 2
cmd python3 tests/proto.py idle $HOST $PORT 2
stop_server
check "idle timeout fired" grep -q "ERR TIMEOUT" "$OUT"

# ------------------------------------------------------------------
race_loop() {  # race_loop <server binary> <iterations> <log name>
    local bin=$1 n=$2 name=$3 ok=0
    : > "$EV/$name.txt"
    for it in $(seq 1 "$n"); do
        SERVER=$bin start_server "$DATA/srv_$it.txt" -r
        printf 'iteration %2d: ' "$it" >> "$EV/$name.txt"
        python3 tests/proto.py race $HOST $PORT 101 12 5 >> "$EV/$name.txt" 2>&1 && ok=$((ok+1))
        printf 'iteration %2d (last seat): ' "$it" >> "$EV/$name.txt"
        python3 tests/proto.py lastseat $HOST $PORT 102 4 >> "$EV/$name.txt" 2>&1 && ok=$((ok+1))
        stop_server
        cat "$DATA/srv_$it.txt" >> "$EV/${name}_server.txt"
    done
    echo "$ok/$((2 * n)) race checks passed" >> "$EV/$name.txt"
    [ "$ok" -eq $((2 * n)) ]
}

h "8. Race test: 12 clients register for event 101 (capacity 5) at the same instant, 20 iterations"
race_loop ./server 20 race_test
cat "$EV/race_test.txt" >> "$OUT"
check "race test 20/20 iterations: exactly 5 winners, last seat exactly 1 winner" grep -q "^40/40 race checks passed" "$EV/race_test.txt"

if [ -x ./server_tsan ]; then
    h "ThreadSanitizer: race test against server_tsan (5 iterations)"
    race_loop ./server_tsan 5 race_test_tsan
    cat "$EV/race_test_tsan.txt" >> "$OUT"
    if grep -q "WARNING: ThreadSanitizer" "$EV/race_test_tsan_server.txt"; then
        echo "ThreadSanitizer reported data races!" | tee -a "$OUT"; FAIL=$((FAIL+1))
    else
        echo "ThreadSanitizer: no data races reported" | tee -a "$OUT"; PASS=$((PASS+1))
    fi
fi

h "SUMMARY"
echo "checks passed: $PASS  failed: $FAIL" | tee -a "$OUT"
[ "$FAIL" -eq 0 ]
