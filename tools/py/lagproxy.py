"""UDP lag, jitter and loss proxy for testing the rollback netplay on one PC.

GekkoNet matches a remote's packets by their source address, so the proxy uses one socket per side. Side 1 is
started with peer=127.0.0.1:P1 and side 2 with peer=127.0.0.1:P2 (P1 and P2 are the proxy's ports). A packet that
side 1 sends to P1 leaves from P2 towards side 2's own port, and a packet side 2 sends to P2 leaves from P1 towards
side 1's own port. Every packet gets a one-way delay (so RTT = 2 x delay), random jitter, and may be dropped or
duplicated. Without --reorder, jitter never reorders packets (a packet is not released before the one ahead of it).

  python -I tools/py/lagproxy.py --side1 7400 --side2 7401 --p1 7410 --p2 7411 --delay 60 --jitter 10 --loss 1
  UltimateArcade.exe --net-test set=mk side=1 port=7400 peer=127.0.0.1:7410 delay=2 frames=2400 log=a.txt
  UltimateArcade.exe --net-test set=mk side=2 port=7401 peer=127.0.0.1:7411 delay=2 frames=2400 log=b.txt

Options: --delay MS (one way, each direction), --jitter MS (+/- uniform per packet), --loss PERCENT, --dup PERCENT,
--reorder, --seed N, --idle-exit SEC (quit after that long without traffic, once traffic has started; default 3),
--duration SEC (hard stop). Prints one stats line to stdout at exit. Standard library only; Ctrl-C also stops it.
"""
import argparse
import heapq
import random
import select
import socket
import sys
import time


def make_socket(port):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("127.0.0.1", port))
    s.setblocking(False)
    if sys.platform == "win32":
        try:  # a closed peer must not make recvfrom fail with WSAECONNRESET
            s.ioctl(socket.SIO_UDP_CONNRESET, False)
        except (AttributeError, OSError, ValueError):
            pass
    return s


def main():
    ap = argparse.ArgumentParser(description="UDP lag/jitter/loss proxy between two rollback netplay sides.")
    ap.add_argument("--side1", type=int, required=True, help="UDP port of side 1's app")
    ap.add_argument("--side2", type=int, required=True, help="UDP port of side 2's app")
    ap.add_argument("--p1", type=int, required=True, help="proxy port that side 1 uses as its peer")
    ap.add_argument("--p2", type=int, required=True, help="proxy port that side 2 uses as its peer")
    ap.add_argument("--delay", type=float, default=0.0, help="one-way delay in ms, each direction")
    ap.add_argument("--jitter", type=float, default=0.0, help="+/- ms of random delay per packet")
    ap.add_argument("--loss", type=float, default=0.0, help="percent of packets dropped")
    ap.add_argument("--dup", type=float, default=0.0, help="percent of packets duplicated")
    ap.add_argument("--reorder", action="store_true", help="let jitter reorder packets")
    ap.add_argument("--seed", type=int, default=None)
    ap.add_argument("--idle-exit", type=float, default=3.0, help="exit after this many idle seconds once traffic began")
    ap.add_argument("--duration", type=float, default=0.0, help="hard stop after this many seconds (0 = none)")
    a = ap.parse_args()

    rng = random.Random(a.seed)
    if sys.platform == "win32":
        try:  # 1 ms timer resolution so small delays are accurate
            import ctypes
            ctypes.windll.winmm.timeBeginPeriod(1)
        except Exception:
            pass
    s1, s2 = make_socket(a.p1), make_socket(a.p2)
    # key: socket the packet arrives on -> (socket it leaves from, destination, direction index)
    route = {s1: (s2, ("127.0.0.1", a.side2), 0), s2: (s1, ("127.0.0.1", a.side1), 1)}
    heap = []  # (due, seq, out_socket, dest, data)
    last_due = [0.0, 0.0]
    st = {"rx": [0, 0], "tx": [0, 0], "drop": [0, 0], "dup": [0, 0], "bytes": [0, 0], "dsum": [0.0, 0.0], "dmax": [0.0, 0.0]}
    seq = 0
    start = time.perf_counter()
    last_rx = None
    try:
        while True:
            now = time.perf_counter()
            if a.duration and now - start >= a.duration:
                break
            if last_rx is not None and not heap and now - last_rx >= a.idle_exit:
                break
            timeout = 0.05
            if heap:
                timeout = max(0.0, min(timeout, heap[0][0] - now))
            ready, _, _ = select.select([s1, s2], [], [], timeout)
            now = time.perf_counter()
            for s in ready:
                out, dest, d = route[s]
                while True:
                    try:
                        data, _addr = s.recvfrom(65535)
                    except (BlockingIOError, ConnectionResetError):
                        break
                    last_rx = now
                    st["rx"][d] += 1
                    st["bytes"][d] += len(data)
                    if a.loss and rng.random() * 100 < a.loss:
                        st["drop"][d] += 1
                        continue
                    copies = 1
                    if a.dup and rng.random() * 100 < a.dup:
                        copies = 2
                        st["dup"][d] += 1
                    for _ in range(copies):
                        ms = a.delay + (rng.uniform(-a.jitter, a.jitter) if a.jitter else 0.0)
                        due = now + max(0.0, ms) / 1000.0
                        if not a.reorder:
                            due = max(due, last_due[d])
                        last_due[d] = due
                        seq += 1
                        heapq.heappush(heap, (due, seq, out, dest, data, now, d))
            now = time.perf_counter()
            while heap and heap[0][0] <= now:
                due, _, out, dest, data, t0, d = heapq.heappop(heap)
                try:
                    out.sendto(data, dest)
                except OSError:
                    pass
                st["tx"][d] += 1
                lat = (now - t0) * 1000.0
                st["dsum"][d] += lat
                st["dmax"][d] = max(st["dmax"][d], lat)
    except KeyboardInterrupt:
        pass
    parts = []
    for d, name in enumerate(("1->2", "2->1")):
        n = st["tx"][d]
        avg = st["dsum"][d] / n if n else 0.0
        parts.append("%s rx %d tx %d dropped %d duplicated %d avg delay %.1f ms max %.1f ms" % (
            name, st["rx"][d], n, st["drop"][d], st["dup"][d], avg, st["dmax"][d]))
    print("lagproxy: " + "; ".join(parts), flush=True)


if __name__ == "__main__":
    main()
