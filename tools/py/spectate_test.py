"""Spectating and King of the Hill on this PC, against a local copy of the MK3D server (local_server.py): copies of
UltimateArcade.exe --online-test, each with its own data folder, and every checkpoint's state hash compared.

  python -I spectate_test.py watch <exe> <mk3d-rollback> <work folder> <port> [mk mk2 mk3 umk3]
      for each game: A hosts a lobby and attacks (from 50 s in), B joins and stands, C watches from the start and D
      joins 40 s into the match, catches up and watches the rest. Each copy writes the state's hash at every
      checkpoint of each match (hashlog=): the players' must agree, and each viewer's must equal theirs. The viewers'
      games also check themselves against the players' CHECK packets as they watch, and their results against the
      server's.
  python -I spectate_test.py koth <exe> <mk3d-rollback> <work folder> <port> [game]
      King of the Hill with three copies: A (attacks: the king) and B play, C waits in line watching; B loses and
      goes to the back of the line, C plays A next while B watches; the watchers rate the wins.

The server uses <port> and <port>+1, the copies' games <port>+10, +20, ... Every process started here is stopped by
its own handle only. A copy prints TEST OK or TEST FAILED; its output is <work>/<game>/<copy>.out.txt.
"""
import os
import re
import subprocess
import sys
import time

SERVER_PY = os.path.join(os.path.dirname(os.path.abspath(__file__)), "local_server.py")


def start_server(mk3d, work, port):
    os.makedirs(work, exist_ok=True)
    log = open(os.path.join(work, "server.log"), "w")
    p = subprocess.Popen([sys.executable, "-I", "-B", SERVER_PY, mk3d, os.path.join(work, "srv"), str(port),
                          str(port + 1)], stdout=subprocess.PIPE, stderr=log, text=True)
    line = p.stdout.readline().split()
    if not line or line[0] != "READY":
        p.kill()
        raise SystemExit("the server did not start: %r" % line)
    return p, line[2]


def run_copies(exe, work, port, fp, copies, timeout):
    """copies: [(tag, [args], seconds to wait before starting it)]; returns {tag: (exit code, output)}"""
    procs = {}
    for i, (tag, args, delay) in enumerate(copies):
        if delay:
            time.sleep(delay)
        data = os.path.join(work, "data-" + tag)
        os.makedirs(data, exist_ok=True)
        env = dict(os.environ, MKA_DATA_DIR=data)
        out = open(os.path.join(work, tag + ".out.txt"), "w")
        argv = [exe, "--online-test", "server=127.0.0.1:%d" % port, "fp=" + fp, "port=%d" % (port + 10 * (i + 1)),
                "timeout=%d" % timeout] + args
        procs[tag] = (subprocess.Popen(argv, env=env, stdout=out, stderr=subprocess.STDOUT), out)
    results = {}
    end = time.time() + timeout + 60
    for tag, (p, out) in procs.items():
        try:
            rc = p.wait(max(1, end - time.time()))
        except subprocess.TimeoutExpired:
            p.kill()
            rc = "killed"
        out.close()
        text = open(os.path.join(work, tag + ".out.txt"), errors="replace").read()
        results[tag] = (rc, text)
        verdict = [line for line in text.splitlines() if line.startswith("TEST ")]
        print("  %s: exit %s, %s" % (tag, rc, verdict[-1] if verdict else "no verdict"), flush=True)
    return results


def read_hashes(path):
    """{match: {who (p1, p2, watch): {frame: hash}}}"""
    out = {}
    if os.path.exists(path):
        for line in open(path):
            m = re.match(r"match (\S+) (\S+) frame (\d+) state ([0-9a-f]+) stage (-?\d+)", line)
            if m:
                out.setdefault(m.group(1), {}).setdefault(m.group(2), {})[int(m.group(3))] = m.group(4)
    return out


def compare(logs):
    """logs: {copy: hash log}. Each match: the players' checkpoints against each other, every viewer's against
    theirs. True when all agree and each viewer had some."""
    per = {tag: read_hashes(p) for tag, p in logs.items()}
    ok = True
    for match in sorted(set().union(*per.values())):
        players = {who: h[match][who] for h in per.values() if match in h for who in ("p1", "p2") if who in h[match]}
        if len(players) != 2:
            print("  match %s: a player's log is missing" % match)
            ok = False
            continue
        p1, p2 = players["p1"], players["p2"]
        both = sorted(set(p1) & set(p2))
        bad = [f for f in both if p1[f] != p2[f]]
        print("  match %s: the players agree at %d of %d checkpoints (frames 0-%d)%s" % (
            match, len(both) - len(bad), len(both), both[-1] if both else -1,
            ", first difference at frame %d" % bad[0] if bad else ""))
        ok = ok and not bad
        for tag, h in sorted(per.items()):
            w = h.get(match, {}).get("watch")
            if not w:
                continue
            seen = sorted(set(w) & set(p1))
            diff = [f for f in seen if w[f] != p1[f]]
            print("    viewer %s: %d of %d checkpoints equal to the players' (frames %d-%d)%s" % (
                tag, len(seen) - len(diff), len(seen), seen[0] if seen else -1, seen[-1] if seen else -1,
                ", first difference at frame %d" % diff[0] if diff else ""))
            ok = ok and bool(seen) and not diff
    return ok


def fresh(folder, names):
    os.makedirs(folder, exist_ok=True)
    for n in names:
        p = os.path.join(folder, n)
        if os.path.exists(p):
            os.remove(p)


def watch_test(exe, mk3d, work, port, games):
    srv, fp = start_server(mk3d, work, port)
    allok = True
    try:
        for game in games:
            gw = os.path.join(work, game)
            fresh(gw, ["code.txt"] + ["hash-%s.txt" % t for t in "abcd"])
            code = os.path.join(gw, "code.txt")
            logs = {t: os.path.join(gw, "hash-%s.txt" % t) for t in "abcd"}
            # the same four accounts in every game: the server turns away a PC after 10 failed sign-ins in 5 minutes,
            # and each new account's first is one
            common = ["game=" + game, "pass=testpass123", "codefile=" + code]
            copies = [
                # the attacker starts 50 s into the match, so a viewer 40 s late has a while to catch up and watch
                ("a", common + ["name=speca", "autoplay=attack@3000", "lobby=host", "hashlog=" + logs["a"]], 0),
                ("b", common + ["name=specb", "autoplay=idle", "lobby=join", "hashlog=" + logs["b"]], 1),
                ("c", common + ["name=specc", "lobby=watch", "watch=1", "hashlog=" + logs["c"]], 1),
                ("d", common + ["name=specd", "lobby=watch", "watch=1", "watch_after=40",
                                "hashlog=" + logs["d"]], 1),
            ]
            print("=== %s" % game, flush=True)
            res = run_copies(exe, gw, port, fp, copies, 420)
            ok = all(rc == 0 for rc, _ in res.values())
            for tag in "cd":
                for line in res[tag][1].splitlines():
                    if "game: caught_up" in line or "game: watched" in line:
                        print("  %s: %s" % (tag, line[6:]))
            ok = compare(logs) and ok
            print("=== %s: %s" % (game, "PASS" if ok else "FAIL"), flush=True)
            allok = allok and ok
    finally:
        srv.kill()
        srv.wait()
    return allok


def koth_test(exe, mk3d, work, port, game):
    srv, fp = start_server(mk3d, work, port)
    try:
        gw = os.path.join(work, "koth-" + game)
        fresh(gw, ["code.txt"] + ["hash-%s.txt" % t for t in "abc"])
        code = os.path.join(gw, "code.txt")
        logs = {t: os.path.join(gw, "hash-%s.txt" % t) for t in "abc"}
        common = ["game=" + game, "pass=testpass123", "codefile=" + code]
        copies = [
            ("a", common + ["name=hilla", "autoplay=attack", "lobby=host", "koth=1", "matches=2",
                            "hashlog=" + logs["a"]], 0),
            ("b", common + ["name=hillb", "autoplay=idle", "lobby=join", "matches=1", "watch=1", "rate=7",
                            "hashlog=" + logs["b"]], 1),
            ("c", common + ["name=hillc", "autoplay=idle", "lobby=join", "matches=1", "watch=1", "rate=9",
                            "hashlog=" + logs["c"]], 6),
        ]
        print("=== King of the Hill, %s" % game, flush=True)
        res = run_copies(exe, gw, port, fp, copies, 600)
        ok = all(rc == 0 for rc, _ in res.values())
        for tag in "abc":
            for line in res[tag][1].splitlines():
                if line.startswith("notice: test: hill") or line.startswith("notice: You gave") or \
                        "game: watched" in line or "game: caught_up" in line:
                    print("  %s: %s" % (tag, line))
        ok = compare(logs) and ok
        print("=== King of the Hill, %s: %s" % (game, "PASS" if ok else "FAIL"), flush=True)
        return ok
    finally:
        srv.kill()
        srv.wait()


if __name__ == "__main__":
    if len(sys.argv) < 6 or sys.argv[1] not in ("watch", "koth"):
        raise SystemExit(__doc__)
    kind, exe, mk3d, work, port = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4], int(sys.argv[5])
    if kind == "watch":
        sys.exit(0 if watch_test(exe, mk3d, work, port, sys.argv[6:] or ["mk", "mk2", "mk3", "umk3"]) else 1)
    sys.exit(0 if koth_test(exe, mk3d, work, port, (sys.argv[6:] or ["umk3"])[0]) else 1)
