"""Scripted tournament players for the arcade app, against tools/py/local_server.py (ports 20000-20099 only).

  python -I arcade_tourbots.py <mk3d-rollback repo> --port 20000 --fp <fingerprint> [options]

MK3D's server/tourbots.py cannot do this: its hello has no `product`. These bots send their own hello (product
mkarcade, features players, invite, tournament) over MK3D's server.client.Connection (read from <repo>, which is not
changed), each one a launcher with a simulated game (server.client.play_one_match: the result comes from the match's
seed, so two bots always agree). A bot whose match is against one of the `--real` players cannot play it (the real
app plays the real game, which a bot cannot join), so it leaves the tournament at once and the real player walks
over: a forfeit, which is one of the cases the app has to show.

  --create  the first bot makes the tournament (--size 8|16, --double), writes its code to --codefile, waits for
            --players members, and starts it. With --real it shuffles the draw until every match can be foreseen:
            two real players meet only if one is `attack` and one `idle`, whose match the attacker wins (a bot
            that meets a real player leaves). Without --codefile the bots join --code.
  --spawn   starts the real app copies named in --real (`name:attack|idle,...`, each with its own data folder under
            --data and its own game port from --first-port) with --online-test tour=join, waits for them to end,
            and checks their view of the tournament (the matches and results they print) against the rules above.
            Exit code 0 only when every copy printed TEST OK and the check passed.
"""
import argparse
import asyncio
import os
import re
import secrets
import subprocess
import sys
import time

ap = argparse.ArgumentParser()
ap.add_argument("repo", help="the mk3d-rollback repo (its server package is imported, nothing is changed there)")
ap.add_argument("--host", default="127.0.0.1")
ap.add_argument("--port", type=int, default=20000)
ap.add_argument("--fp", required=True, help="the server certificate's fingerprint (local_server.py prints it)")
ap.add_argument("--game", default="umk3")
ap.add_argument("--bots", type=int, default=4, help="how many bots (the first makes the tournament with --create)")
ap.add_argument("--prefix", default="tb")
ap.add_argument("--create", action="store_true")
ap.add_argument("--size", type=int, default=8, choices=(8, 16))
ap.add_argument("--double", action="store_true")
ap.add_argument("--players", type=int, default=0, help="members to wait for before starting (default: all bots + real)")
ap.add_argument("--private", default="", help="a password for the tournament")
ap.add_argument("--code", default="")
ap.add_argument("--codefile", default="")
ap.add_argument("--real", default="", help="name:attack|idle,... the real app copies")
ap.add_argument("--min-real", type=int, default=2, help="real players' matches a draw must give at least")
ap.add_argument("--game-seconds", type=float, default=0.5, help="how long a simulated game lasts")
ap.add_argument("--hold", type=float, default=0.0, help="a bot's ready comes this many seconds after its match is up")
ap.add_argument("--stall", default="", help="names of bots that never ready (they forfeit when the time runs out)")
ap.add_argument("--no-start", action="store_true", help="make the tournament and leave it open (for screenshots)")
ap.add_argument("--stay", type=float, default=0.0, help="stay this many seconds after the tournament is over")
ap.add_argument("--spawn", action="store_true")
ap.add_argument("--exe", default="")
ap.add_argument("--data", default="", help="a folder for the copies' data folders and logs")
ap.add_argument("--first-port", type=int, default=20010)
ap.add_argument("--timeout", type=int, default=900)
ap.add_argument("--watch", action="store_true", help="the idle real copies watch a match once they are out (tourwatch=1)")
ap.add_argument("--quiet", action="store_true")
args = ap.parse_args()
assert 20000 <= args.port <= 20099, "local server ports only (20000-20099)"
assert args.host == "127.0.0.1"
sys.path.insert(0, args.repo)
from server import client as C  # noqa: E402
from server import protocol as P  # noqa: E402
from server.tournament import BYE, Bracket  # noqa: E402

REAL = dict(item.split(":") for item in args.real.split(",") if item)
STALL = set(n for n in args.stall.split(",") if n)


def say(text):
    if not args.quiet:
        print(text, flush=True)


# ----------------------------------------------------------------------------------------------------- the draw

def foreseeable(order, double):
    """Plays the draw out under the rules above: (real matches played, or None when one cannot be foreseen)."""
    b = Bracket(list(order), double)
    played = 0
    for _ in range(200):
        ready = b.ready()
        if not ready:
            break
        for node in ready:
            a, c = node.slots
            ra, rc = a in REAL, c in REAL
            if ra and rc:
                if REAL[a] == REAL[c]:
                    return None
                b.start(node.id)
                b.report(node.id, a if REAL[a] == "attack" else c, (2, 0))
                played += 1
            elif ra or rc:
                b.start(node.id)
                b.forfeit(node.id, c if ra else a)  # the bot leaves
            else:
                b.start(node.id)
                b.report(node.id, a, (2, 0))
    return played if b.done else None


# --------------------------------------------------------------------------------------------------------- bots

async def bot(i, state):
    name = f"{args.prefix}{i + 1}"
    conn = C.Connection(args.host, args.port, fingerprint=args.fp)
    udp = await C.UdpPeer.open("127.0.0.1", 0)
    try:
        await conn.connect(hello=False)
        conn.welcome = await conn.request({"type": "hello", "proto": P.PROTO, "client": "arcade-tourbots",
                                           "version": "0.2.0", "product": "mkarcade", "os": "windows",
                                           "features": ["players", "invite", "tournament"]})
        await conn.register(name, secrets.token_urlsafe(12))
        await udp.hello((args.host, int(conn.welcome["udp_port"])), conn.account["udp_token"], timeout=3)
        if i == 0 and args.create:
            made = await conn.request({"type": "tournament_create", "game": args.game, "size": args.size,
                                       "double": args.double, "rounds": 3, "password": args.private})
            code = made["tournament"]["id"]
            say(f"[{name}] made tournament {code}")
            if args.codefile:
                with open(args.codefile, "w") as f:
                    f.write(code)
            state["code"].set_result(code)
        else:
            code = await state["code"]
            await asyncio.sleep(0.15 * i)
            await conn.request({"type": "tournament_join", "tournament": code, "password": args.private})
        started = False
        shuffles = 0
        readied = set()
        left = False
        while True:
            msg = await conn.expect(timeout=args.timeout, pred=lambda m: m.get("type") in (
                "tournament", "tournament_left", "match_found", "tournament_chat"))
            kind = msg["type"]
            if kind == "tournament_chat":
                if i == 0 and not msg.get("from"):
                    say(f"  -- {msg.get('text')}")
                continue
            if kind == "tournament_left":
                say(f"[{name}] out of the tournament: {msg.get('reason')}")
                return
            if kind == "match_found":
                final = await C.play_one_match(conn, udp, server_host=args.host, game_seconds=args.game_seconds,
                                               say=lambda t: None, found=msg)
                say(f"[{name}] match over: {final.get('type')} {final.get('status', final.get('reason', ''))}")
                continue
            t = msg["tournament"]
            if t["state"] == "open":
                if i == 0 and args.create and not started and not args.no_start and len(t["members"]) >= state["players"]:
                    names = [m["name"] for m in t["members"]]
                    real_matches = foreseeable(names, args.double) if REAL else 0
                    if real_matches is not None and real_matches >= (args.min_real if REAL else 0):
                        started = True
                        say(f"[{name}] draw after {shuffles} shuffles: {', '.join(names)}")
                        conn.send({"type": "tournament_start"})
                    else:
                        shuffles += 1
                        if shuffles > 20000:
                            raise TimeoutError("no draw suits the real players")
                        conn.send({"type": "tournament_shuffle"})
                continue
            if t["state"] == "done":
                state["done"].add(name)
                if args.stay:
                    await asyncio.sleep(args.stay)
                return
            for m in t["matches"]:
                if m["state"] == "ready" and name in (m["a"], m["b"]) and m["id"] not in readied:
                    opp = m["b"] if m["a"] == name else m["a"]
                    if opp in REAL:
                        say(f"[{name}] meets the real player {opp}: leaves ({m['id']})")
                        left = True
                        conn.send({"type": "tournament_leave"})
                    elif name in STALL:
                        pass  # never ready: the server forfeits it in time
                    else:
                        readied.add(m["id"])
                        if args.hold:
                            await asyncio.sleep(args.hold)
                        conn.send({"type": "tournament_ready", "ready": True})
    except (C.ServerError, TimeoutError, ConnectionError) as exc:
        say(f"[{name}] FAILED: {exc!r}")
        state["failed"].append(name)
    finally:
        udp.close()
        await conn.close()


# --------------------------------------------------------------------------------------- the real copies, the check

def spawn_apps(code_file):
    if not (args.exe and args.data):
        sys.exit("--spawn needs --exe and --data")
    procs = []
    for k, (name, kind) in enumerate(REAL.items()):
        folder = os.path.join(args.data, f"app-{name}")
        os.makedirs(folder, exist_ok=True)
        env = dict(os.environ, MKA_DATA_DIR=folder, QSG_RENDER_LOOP="basic")
        out = open(os.path.join(args.data, f"app-{name}.txt"), "w", encoding="utf-8")
        argv = [args.exe, "--online-test", f"name={name}", "pass=testpass123", f"game={args.game}", f"autoplay={kind}",
                "tour=join", f"codefile={code_file}", f"server={args.host}:{args.port}", f"fp={args.fp}",
                f"port={args.first_port + 2 * k}", f"timeout={args.timeout}"]
        if args.watch and kind == "idle":
            argv.append("tourwatch=1")
        procs.append((name, subprocess.Popen(argv, env=env, stdout=out, stderr=subprocess.STDOUT)))
        say(f"started {name} ({kind}) as pid {procs[-1][1].pid}")
    return procs


def check(texts):
    """What the real copies saw of the finished tournament against the rules in the docstring. Returns problems."""
    problems = []
    seen = None
    if args.watch and not any("bracket match(es) to the end" in text for text in texts.values()):
        problems.append("--watch: no copy watched a bracket match to its end")
    for name, text in texts.items():
        if "TEST OK" not in text:
            problems.append(f"{name} did not print TEST OK: {text.strip().splitlines()[-1:]}")
        matches = {}
        for m in re.finditer(r"test: match (\S+) a=(\S*) b=(\S*) winner=(\S*) score=(\S+) how=(\S+)", text):
            matches[m.group(1)] = m.groups()[1:]
        results = re.findall(r"test: results (.*)", text)
        mine = (matches, results[-1] if results else "")
        if seen is None:
            seen = mine
        elif mine != seen:
            problems.append(f"{name} saw another bracket or other results than the first copy")
    if not seen or not seen[0]:
        return problems + ["no copy printed the bracket"]
    matches, results = seen
    played_real = 0
    for node, (a, b, winner, score, how) in matches.items():
        if not a or not b or how == "none":
            continue
        ra, rb = a in REAL, b in REAL
        if how == "played":
            if ra and rb:
                played_real += 1
                if REAL[a] != REAL[b]:
                    want = a if REAL[a] == "attack" else b
                    if winner != want:
                        problems.append(f"{node}: {a} ({REAL[a]}) against {b} ({REAL[b]}): {winner} won, {want} should have")
            elif ra or rb:
                problems.append(f"{node}: a real player played a bot ({a} {b})")
        elif how == "forfeit":
            loser = b if winner == a else a
            if loser in REAL:
                problems.append(f"{node}: the real player {loser} forfeited")
            elif not ((ra or rb) and winner in REAL) and not STALL:
                problems.append(f"{node}: {loser} forfeited without a real opponent")
    if played_real < args.min_real:
        problems.append(f"only {played_real} real matches were played, {args.min_real} wanted")
    print(f"checked {len(matches)} matches, {played_real} between real players; results: {results}")
    return problems


async def main():
    n = args.bots
    state = {"code": asyncio.get_running_loop().create_future(), "done": set(), "failed": [],
             "players": args.players or (n + len(REAL))}
    if args.code:
        state["code"].set_result(args.code)
    elif not args.create:
        sys.exit("a bot needs --create or --code")
    code_file = args.codefile
    procs = []
    if args.spawn:
        if not code_file:
            code_file = os.path.join(args.data, "code.txt")
            args.codefile = code_file
        if os.path.exists(code_file):
            os.remove(code_file)
        procs = spawn_apps(code_file)
    tasks = [asyncio.create_task(bot(i, state)) for i in range(n)]
    t0 = time.time()
    if procs:
        loop = asyncio.get_running_loop()
        while any(p.poll() is None for _, p in procs) and time.time() - t0 < args.timeout + 60:
            await asyncio.sleep(1)
        for name, p in procs:
            if p.poll() is None:
                say(f"{name} (pid {p.pid}) did not end: killing it")
                p.kill()
        # the bots that are still in it stop too
        for t in tasks:
            t.cancel()
        await asyncio.gather(*tasks, return_exceptions=True)
        texts = {name: open(os.path.join(args.data, f"app-{name}.txt"), encoding="utf-8", errors="replace").read()
                 for name, _ in procs}
        problems = check(texts)
        for p in problems:
            print("PROBLEM:", p)
        ok = not problems and all(p.returncode == 0 for _, p in procs)
        print("TOURNAMENT CHECK OK" if ok else "TOURNAMENT CHECK FAILED", f"({time.time() - t0:.0f} s)")
        return 0 if ok else 1
    await asyncio.gather(*tasks, return_exceptions=True)
    return 1 if state["failed"] else 0


sys.exit(asyncio.run(main()))
