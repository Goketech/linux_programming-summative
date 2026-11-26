#!/usr/bin/env python3
"""proto.py - raw-protocol test helpers for the Project 5 server.

  proto.py raw   HOST PORT "LINE" ["LINE" ...]   send lines, print every reply
  proto.py race  HOST PORT EVENT N_CLIENTS EXPECT_OK
        N clients authenticate first, wait on a threading.Barrier, then all
        send REGISTER at the same instant. Asserts exactly EXPECT_OK succeed.
  proto.py lastseat HOST PORT EVENT CAPACITY
        fills EVENT to CAPACITY-1 sequentially, then two students race for
        the last seat. Asserts exactly one OK and one ERR FULL.
  proto.py idle  HOST PORT SECONDS                stay silent, show timeout reply
"""
import socket
import sys
import threading
import time


class Conn:
    def __init__(self, host, port):
        self.s = socket.create_connection((host, port), timeout=15)
        self.f = self.s.makefile("r", encoding="utf-8", newline="\n")

    def line(self):
        data = self.f.readline()
        return data.rstrip("\r\n") if data else None

    def send(self, text):
        self.s.sendall((text + "\n").encode())

    def cmd(self, text):
        self.send(text)
        first = self.line()
        out = [first]
        if first and first.startswith("OK EVENTS"):
            while True:
                nxt = self.line()
                out.append(nxt)
                if nxt in (None, "END"):
                    break
        return out

    def close(self):
        try:
            self.s.close()
        except OSError:
            pass


def raw(host, port, lines):
    c = Conn(host, port)
    print("<<", c.line())
    for ln in lines:
        print(">>", ln)
        for r in c.cmd(ln):
            print("<<", r)
        if ln.upper() == "QUIT":
            break
    c.close()


def race(host, port, event, n, expect_ok, first_id=1001, expect_count=None):
    if expect_count is None:
        expect_count = expect_ok
    barrier = threading.Barrier(n)
    results = [None] * n

    def worker(i):
        sid = f"S{first_id + i}"
        c = Conn(host, port)
        c.line()
        assert c.cmd(f"AUTH {sid}")[0].startswith("OK AUTH"), sid
        barrier.wait()                       # everybody fires together
        results[i] = (sid, c.cmd(f"REGISTER {event}")[0])
        c.cmd("QUIT")
        c.close()

    threads = [threading.Thread(target=worker, args=(i,)) for i in range(n)]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    ok = [r for r in results if r and r[1].startswith("OK REGISTERED")]
    full = [r for r in results if r and r[1].startswith("ERR FULL")]
    c = Conn(host, port)
    c.line()
    c.cmd("AUTH S1015")
    listing = c.cmd("LIST")
    c.cmd("QUIT")
    c.close()
    row = next(x for x in listing if x and x.startswith(f"EVENT {event}|"))
    registered = int(row.split("|")[3])
    winners = " ".join(sorted(s for s, _ in ok))
    verdict = len(ok) == expect_ok and len(full) == n - expect_ok and registered == expect_count
    print(f"clients={n} OK={len(ok)} ERR_FULL={len(full)} server_count={registered} "
          f"winners=[{winners}] -> {'PASS' if verdict else 'FAIL'}")
    return verdict


def lastseat(host, port, event, capacity):
    for i in range(capacity - 1):              # leave exactly one seat
        c = Conn(host, port)
        c.line()
        c.cmd(f"AUTH S{1001 + i}")
        c.cmd(f"REGISTER {event}")
        c.cmd("QUIT")
        c.close()
    return race(host, port, event, 2, 1, first_id=1001 + capacity - 1, expect_count=capacity)


def idle(host, port, seconds):
    c = Conn(host, port)
    print("<<", c.line())
    c.s.settimeout(seconds + 10)
    start = time.time()
    print(f".. staying silent (server idle timeout should fire in ~{seconds}s)")
    msg = c.line()
    print(f"<< {msg}   (after {time.time() - start:.1f}s)")
    print("<<", c.line(), " (None = server closed the socket)")
    c.close()


if __name__ == "__main__":
    mode, host, port = sys.argv[1], sys.argv[2], int(sys.argv[3])
    rest = sys.argv[4:]
    if mode == "raw":
        raw(host, port, rest)
    elif mode == "race":
        sys.exit(0 if race(host, port, int(rest[0]), int(rest[1]), int(rest[2])) else 1)
    elif mode == "lastseat":
        sys.exit(0 if lastseat(host, port, int(rest[0]), int(rest[1])) else 1)
    elif mode == "idle":
        idle(host, port, int(rest[0]))
    else:
        sys.exit(__doc__)
