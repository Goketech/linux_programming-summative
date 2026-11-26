# Project 5 - Concurrent TCP University Event Registration System

## Purpose
A multi-client TCP server that authenticates students and lets them
register for university events with limited seats, plus a terminal client.
The server is **thread-per-client**, and every seat assignment is atomic,
so the system never over-books an event or double-registers a student, no
matter how many clients race.

Events:
| ID | Event | Capacity |
|----|-------|----------|
| 101 | AI Workshop | 5 |
| 102 | Cybersecurity Seminar | 4 |
| 103 | Research Conference | 6 |

Registered students: `S1001` … `S1015` (`students.txt`).

## Requirements
Linux, gcc, pthreads. `python3` is needed for the automated race tests.

## Files
| File | Description |
|------|-------------|
| `server.c` | multithreaded server |
| `client.c` | interactive and scriptable client |
| `common.h` | protocol description, `read_line()` and `send_all()` helpers |
| `students.txt` | registered student IDs (one per line) |
| `tests/demo.sh` | runs every scenario and writes the logs to `../evidence/p5/` |
| `tests/proto.py` | raw-protocol helper: race test, last-seat test, idle test |
| `Makefile` | `make`, `make tsan`, `make test` / `make demo`, `make reset`, `make clean` |

## Compilation
```bash
make                      # server + client  (gcc -Wall -Wextra -O2 -pthread)
make tsan                 # server_tsan, built with -fsanitize=thread
```

## Execution
```bash
./server [port] [-s students.txt] [-d registrations.txt] [-t idle_seconds] [-r]
./server 8080             # default port 8080, idle timeout 120 s
./server 8080 -r          # -r = start with an empty registrations file

./client 127.0.0.1 8080                 # interactive session
./client 127.0.0.1 8080 S1001           # scripted: authenticate, list events, quit
./client 127.0.0.1 8080 S1001 101       # scripted: authenticate, list, register for 101, quit
make demo                               # run all test scenarios automatically
```
Client exit codes: 0 ok, 1 usage or connect error, 2 authentication failed,
3 registration refused, 4 server closed the connection.

### Example interactive session
```
$ ./client 127.0.0.1 8080
Connected to 127.0.0.1:8080 - University Event Registration Server
Enter your student ID: S1002
Authentication successful. Welcome, S1002!

  ID    Event                    Capacity  Available
  ----  ------------------------ -------- ----------
  101   AI Workshop                     5          5
  102   Cybersecurity Seminar           4          4
  103   Research Conference             6          6

[1] List events  [2] Register for an event  [3] My registrations  [4] Quit
Choice: 2
Event ID: 101
Registration successful: S1002 registered for AI Workshop (seat 1 of 5)
[1] List events  [2] Register for an event  [3] My registrations  [4] Quit
Choice: 4
Registration session closed. Goodbye, S1002.
```
Other outcomes the client shows:
`Authentication failed: unknown student ID 'X9999' (2 attempt(s) left)`,
`Registration failed - duplicate: S1003 is already registered for event 103 (Research Conference)`,
`Registration failed - event unavailable: event 102 (Cybersecurity Seminar) is full (4 of 4 seats taken)`,
`Registration failed - invalid event: event 999 does not exist`,
`Server closed the connection.`

## Protocol (text, one line per message, `\n`-terminated, `\r\n` tolerated)
| Client sends | Server replies |
|--------------|----------------|
| *(on connect)* | `OK WELCOME University Event Registration Server` |
| `AUTH <student_id>` | `OK AUTH <id> authentication successful` / `ERR AUTH_FAILED ...` |
| `LIST` | `OK EVENTS 3`, then `EVENT <id>\|<name>\|<capacity>\|<registered>\|<available>` × 3, then `END` |
| `REGISTER <event_id>` | `OK REGISTERED <id> ...` / `ERR DUPLICATE ...` / `ERR FULL ...` / `ERR NO_SUCH_EVENT ...` / `ERR BAD_REQUEST ...` |
| `MYEVENTS` | `OK MYEVENTS 101,103` (or `-`) |
| `QUIT` | `OK BYE <id>`, then the server closes the socket |
| `LIST`/`REGISTER`/`MYEVENTS` before `AUTH` | `ERR NOT_AUTHENTICATED send AUTH <student_id> first` |
| anything else | `ERR UNKNOWN_COMMAND ...` |
| silent for longer than the idle timeout | `ERR TIMEOUT idle for N s, closing connection` |

TCP is a byte stream, so one `recv()` may return half a line or several
lines. `read_line()` (in `common.h`) buffers bytes per connection and splits
them on `\n`, strips `\r`, and rejects lines longer than 512 bytes.
`send_all()` loops until every byte is sent and uses `MSG_NOSIGNAL`
(`SIGPIPE` is also ignored), so writing to a dead client returns `EPIPE`
instead of killing the server.

## Design
**Concurrency model: thread per client.** The main thread runs
`socket → setsockopt(SO_REUSEADDR) → bind → listen → poll/accept`. For each
connection it allocates a separate `Client` struct on the heap (it never
passes the address of a loop variable), adds it to the connected-clients
list and starts a detached `pthread`. That thread owns the struct and frees
it when the session ends. 12+ simultaneous clients are tested.

**Authentication.** IDs are loaded from `students.txt` at startup. That
table is read-only afterwards, so it needs no lock. A client gets **3
attempts**; after the third failure the server says so and closes the
connection. `LIST` and `REGISTER` are refused until `AUTH` succeeds.

**Shared-resource protection.**
| Shared data | Lock |
|-------------|------|
| `events[]` (seats, registered students) and `registrations.txt` | `events_lock` |
| connected-clients list | `clients_lock` |
| log output | `log_lock` |

**Capacity management and duplicate prevention: no TOCTOU race.**
`register_student()` does the whole decision in *one* critical section:
look up the event → check whether the student is already in its list → check
`registered < capacity` → append the student, increment the count, and
append to the persistence file. Because the check and the update happen
under the same lock, two clients can never both see "1 seat left". The
race test proves it: 12 clients wait on a barrier and send `REGISTER 101`
at the same instant, and in each of 20 iterations exactly 5 succeed and 7
receive `ERR FULL`. The last-seat test, where two students race for the
final seat, has exactly one winner every time.

**Never hold a lock during network I/O.** Responses are formatted from
values copied out under the lock, and `send()` happens after unlocking.
`LIST` takes a snapshot (`memcpy`) of the events, then sends it. A slow or
frozen client therefore can never stall other clients' registrations.

**Unexpected disconnects.** `recv()` returning 0 or an error (for example
the client is killed with `kill -9`) ends the session loop. Cleanup is the
same for every exit path: the client is removed from the list (logged as
"Active clients: N"), the socket is closed and the struct is freed.
Registrations already committed stay valid, and since no lock is held
during I/O nothing is left locked.

**Extras.**
* Timestamped, thread-safe server log of every connect, auth, registration
  and disconnect, including the active-client list.
* Idle timeout through `SO_RCVTIMEO` (default 120 s, `-t` to change).
* Graceful shutdown on `SIGINT`/`SIGTERM`. The handler only sets a flag,
  and worker threads block these signals so they reach the main thread.
  The accept loop stops, every client socket is `shutdown()` to wake its
  thread, the server waits (up to 5 s) for the threads to finish, then
  prints the **final registration table**.
* Persistent storage: each successful registration is appended to
  `registrations.txt` under the same lock. At startup the file is
  replayed, with the same validity, duplicate and capacity rules, so
  registrations survive a restart. `-r` / `make reset` clears it.
* `MYEVENTS` command to list the student's own registrations.

## Tests (`make test`, which runs `tests/demo.sh`)
1 successful authentication · 2 failed authentication (and the 3-attempt
limit, and commands sent before AUTH) · 3 event listing · 4 successful
registration · 5 full event (102 filled to 4/4) · 5b non-existent event · 6
duplicate · 7 twelve simultaneous clients · 8 race test ×20 and last-seat
test ×20 · 9 `kill -9` of a client mid-session, and a client that connects
and closes without sending anything, after which the server keeps serving ·
graceful shutdown with a client still connected · persistence across a
restart · idle timeout · the race test against the ThreadSanitizer build.
The logs are in `evidence/p5/` (`scenarios.txt`, `server_log_*.txt`,
`race_test*.txt`).

## Troubleshooting
* `bind: Address already in use`: another server is running; use another
  port (`./server 9000`).
* `connect: Connection refused`: start the server first and check the port.
* Registrations from an old run are still present: start with `-r` or run
  `make reset`.
