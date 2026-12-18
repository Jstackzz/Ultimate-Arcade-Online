"""p17 probe: what the four arcade MK games keep in RAM when a match ENDS, for won and for DRAWN matches.

Drives a COPY of arcade_fbneo.dll through ctypes, headless, no network, with scripted inputs for both players (the
app's own join: BLOCK past the CMOS screen, coins, start, player 2 joins, then the fighters are picked). It only
reads RAM (FBNeo's "All RAM", FBHeadlessReadAchievementMemory) and presses buttons. Run it with `python -I`;
needs numpy (Pillow only for the contact sheets of --shots).

  python -I p17_probe.py --dll C:/scratch/arcade_fbneo.dll --roms C:/Users/Owner/Desktop/UMKL --work C:/scratch/w \
        umk3 --suite all            the standard scenarios (MAIN, end_specs below) and a table of the sign
  python -I p17_probe.py ... umk3 "draw|I|8000" "win|A1:a2 I|4500||||200"     scenarios of your own
  options: --watch 0xa266,0xa2c2 (more bytes to list), --rec (every quiet byte's timeline, rec.pkl, for mining)

A scenario is  tag|plan|frames|jitter|p1 moves|p2 moves|shot interval|stop|shot window  (trailing fields optional):
  jitter: idle frames before the picks (other timing); p1/p2 moves: select-screen cursor moves, comma separated
  stop: frames to run on after the sign has stood (default 1500; 0 = run all frames); shots: a picture every N frames
  (contact sheets sheet-N.png in W/<tag>/, labelled run frame / mode byte / wins; window "lo-hi" limits them)
  plan: MODE[:COND] tokens run in order, each until its COND turns true
    MODE  I both idle | A1, A2 player 1 or 2 walks in and punches, the other stands still | X both attack
          M both mash random buttons | S both press START now and then | C both put a coin in | SC both
          DK, DK1, DK2 write 0 into both / player 1's / player 2's health byte once (then idle); EQ<N> writes N (default 100) into
          both; W both walk to and fro in place (input, no hits)
          K1, K2, K12 one START press by player 1, 2, both, as the app's CoinPilot sends it (coin, coin, START 26
          frames later)
    COND  a<N> p1 wins >= N | b<N> p2 wins >= N | w<N> total wins >= N | f<N> run frame >= N | r<N> N rounds over
          (the mode byte went to 5 N times) | s<N> the fight has been running N frames (mode byte 2 that long)
          | none: to the end
    "A1:a2 I" = player 1 wins the match, then nobody does anything; "A1:r1 A2:r2 A1:r3 I" = p1, p2, p1 win rounds

The mode byte MODE (found by this research; see p17-draw-signs.md): 4 join, 13/9/7 select and versus, 6 and 7 a round
starting, 2 the fight, 5 round over, 3 after a won match, 11 game over, 19 (umk3, mk3) the enter-a-code screen,
1 attract, 20 (umk3) a credit/start in the attract. SIGN = {11, 19, 1}
# per player "in the game" bytes (3 attract, 4 joined, 1 fighting, 2 continue screen, 0 out): both 0 = nobody plays
PFLAG = {"umk3": (0xC134, 0xC2AA), "mk3": (0xC130, 0xC2A6), "mk2": (0xC03E, 0xC1B8), "mk": (0xA240, 0xA29C)}
# the two players' health bytes (full 166 in umk3/mk3, 161 in mk2/mk; found by diffing a one-sided fight): a plan's
# DK / DK1 / DK2 mode writes 0 to both / player 1 / player 2 once, to make a double KO or a KO that no punch caused
HEALTH = {"umk3": (0xC14C, 0xC2C2), "mk3": (0xC148, 0xC2BE), "mk2": (0xC05E, 0xC1D8), "mk": (0xA260, 0xA2BC)}
# MK1's cumulative round wins (its 0xA264/0xA2C0 are win STREAKS: they read 255 after a lost round, 1 after W-L-W)
EXTRA = {"mk": (0xA266, 0xA2C2)}: a draw ends in it, a won match does not.
The scenarios of one game run in one process, each from the select-screen state (MKA_StateSave/Load, as rollback
does; a state also loads in another process). Everything the run writes goes under --work.
"""
import argparse
import ctypes
import json
import os
import pickle
import struct
import time
import zlib

import numpy as np

BUTTONS = ["up", "down", "left", "right", "b1", "b2", "b3", "b4", "b5", "b6", "start", "coin", "service", "configure"]
B = {n: i for i, n in enumerate(BUTTONS)}

# the app's round-win counters and battle number / stage words (app/src/GameSession.cpp kRoundRam, kStageRam)
ROUND = {"umk3": (0xC462, 0xC464), "mk3": (0xC458, 0xC45A), "mk2": (0xC36E, 0xC370), "mk": (0xA264, 0xA2C0)}
BATTLE = {"mk": 0xA344, "mk2": 0xC368, "mk3": 0xC452, "umk3": 0xC45C}
STAGE = {"mk": 0xA304, "mk2": 0xC358, "mk3": 0xC442, "umk3": 0xC44C}
# the game's own mode byte, found by this probe (values: see the docstring)
MODE = {"umk3": 0xC12C, "mk3": 0xC12C, "mk2": 0xC03A, "mk": 0xA232}
SIGN = {11, 19, 1}
# per player "in the game" bytes (3 attract, 4 joined, 1 fighting, 2 continue screen, 0 out): both 0 = nobody plays
PFLAG = {"umk3": (0xC134, 0xC2AA), "mk3": (0xC130, 0xC2A6), "mk2": (0xC03E, 0xC1B8), "mk": (0xA240, 0xA29C)}
# the two players' health bytes (full 166 in umk3/mk3, 161 in mk2/mk; found by diffing a one-sided fight): a plan's
# DK / DK1 / DK2 mode writes 0 to both / player 1 / player 2 once, to make a double KO or a KO that no punch caused
HEALTH = {"umk3": (0xC14C, 0xC2C2), "mk3": (0xC148, 0xC2BE), "mk2": (0xC05E, 0xC1D8), "mk": (0xA260, 0xA2BC)}
# MK1's cumulative round wins (its 0xA264/0xA2C0 are win STREAKS: they read 255 after a lost round, 1 after W-L-W)
EXTRA = {"mk": (0xA266, 0xA2C2)}
NRAM = 0x20000  # the part of All RAM that is watched: everything the games' variables live in (RAM+0..0x20000)


# ---------------------------------------------------------------- core
def load_core(path):
    dll = ctypes.CDLL(path)
    sig = {
        "FBHeadlessInit": ([], ctypes.c_int),
        "FBHeadlessExit": ([], None),
        "FBHeadlessSetRomPath": ([ctypes.c_char_p], None),
        "FBHeadlessLoadDriver": ([ctypes.c_char_p], ctypes.c_int),
        "FBHeadlessRunFrame": ([ctypes.c_int], None),
        "FBHeadlessGetVideoBuffer": ([], ctypes.c_void_p),
        "FBHeadlessGetVideoWidth": ([], ctypes.c_int),
        "FBHeadlessGetVideoHeight": ([], ctypes.c_int),
        "FBHeadlessGetVideoPitch": ([], ctypes.c_int),
        "FBHeadlessSetInput": ([ctypes.c_int, ctypes.c_int, ctypes.c_int], None),
        "FBHeadlessReadAchievementMemory": ([ctypes.c_uint, ctypes.c_void_p, ctypes.c_uint], ctypes.c_uint),
        "FBHeadlessWriteAchievementMemory": ([ctypes.c_uint, ctypes.c_uint, ctypes.c_uint], ctypes.c_uint),  # offset, value, size
        "MKA_StateSize": ([], ctypes.c_uint),
        "MKA_StateSave": ([ctypes.c_void_p, ctypes.c_uint], ctypes.c_uint),
        "MKA_StateLoad": ([ctypes.c_void_p, ctypes.c_uint], ctypes.c_int),
        "MKA_SetPaths": ([ctypes.c_char_p, ctypes.c_char_p], None),
    }
    for name, (args, res) in sig.items():
        f = getattr(dll, name)
        f.argtypes = args
        f.restype = res
    return dll


def write_png(path, w, h, pitch, data):
    rows = bytearray()
    for y in range(h):
        row = data[y * pitch:y * pitch + w * 4]
        rows.append(0)
        rgb = bytearray(w * 3)
        rgb[0::3] = row[2::4]
        rgb[1::3] = row[1::4]
        rgb[2::3] = row[0::4]
        rows += rgb

    def chunk(kind, payload):
        c = struct.pack(">I", len(payload)) + kind + payload
        return c + struct.pack(">I", zlib.crc32(kind + payload) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(bytes(rows), 6)) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


class Game:
    def __init__(self, dll, roms, work, name):
        self.core = load_core(dll)
        self.core.FBHeadlessInit()
        nv = os.path.join(work, "nv-" + name)
        os.makedirs(nv, exist_ok=True)
        self.core.MKA_SetPaths(nv.encode(), os.path.join(work, "sup-" + name).encode())
        self.core.FBHeadlessSetRomPath((roms.replace("\\", "/").rstrip("/") + "/").encode())
        if self.core.FBHeadlessLoadDriver(name.encode()):
            raise SystemExit("could not load " + name)
        self.name = name
        self.frame = 0
        self.buf = (ctypes.c_ubyte * 0x240100)()
        self.view = np.frombuffer(self.buf, dtype=np.uint8)
        self.held = set()
        self.hook = None  # called after every frame: hook(frame, ram)

    def set_inputs(self, held):
        for p in range(2):
            for b in range(len(BUTTONS)):
                self.core.FBHeadlessSetInput(p, b, 1 if (p, b) in held else 0)

    def step(self, held=(), draw=0):
        self.set_inputs(held)
        self.core.FBHeadlessRunFrame(draw)
        self.frame += 1
        if self.hook:
            self.hook(self.frame, self.ram())

    def run(self, frames, held=lambda f: set()):
        for _ in range(frames):
            self.step(held(self.frame))

    def ram(self, n=NRAM):
        self.core.FBHeadlessReadAchievementMemory(0, self.buf, n)
        return self.view[:n]

    def poke(self, off, value):
        self.core.FBHeadlessWriteAchievementMemory(off, value, 1)

    def byte(self, off):
        return int(self.ram(off + 1)[off])

    def png(self, path):
        c = self.core
        w, h, pitch = c.FBHeadlessGetVideoWidth(), c.FBHeadlessGetVideoHeight(), c.FBHeadlessGetVideoPitch()
        write_png(path, w, h, pitch, ctypes.string_at(c.FBHeadlessGetVideoBuffer(), pitch * h))

    def save(self):
        n = self.core.MKA_StateSize()
        buf = ctypes.create_string_buffer(n)
        got = self.core.MKA_StateSave(buf, n)
        return buf.raw[:got]

    def load(self, data):
        return self.core.MKA_StateLoad(data, len(data))


# ---------------------------------------------------------------- the join (same as the app's JoinPilot)
def boot_to_select(g, boot=1700):
    g.run(boot, lambda f: {(0, B["b2"]), (1, B["b2"])} if 120 <= f <= 1500 and f % 150 < 4 else set())
    g.run(4, lambda f: {(0, B["coin"]), (1, B["coin"])})
    g.run(30)
    g.run(4, lambda f: {(0, B["start"])})
    g.run(240)
    for _ in range(3):
        g.run(4, lambda f: {(1, B["coin"])})
        g.run(30)
        g.run(4, lambda f: {(1, B["start"])})
        g.run(60)
    g.run(120)


def pick(g, moves1, moves2, jitter):
    """cursor moves (a list of button names, each pressed for 3 frames), then both take a fighter (twice, like ramscan)"""
    g.run(jitter)
    for i in range(max(len(moves1), len(moves2))):
        h = set()
        if i < len(moves1):
            h.add((0, B[moves1[i]]))
        if i < len(moves2):
            h.add((1, B[moves2[i]]))
        g.run(3, lambda f, h=h: h)
        g.run(8)
    g.run(4, lambda f: {(0, B["b1"]), (1, B["b1"])})
    g.run(60)
    g.run(4, lambda f: {(0, B["b1"]), (1, B["b1"])})
    g.run(60)


def at_select(g):
    """boot and join both players; returns (state at the select screen, the mode byte's changes during the boot)"""
    seen = []
    g.hook = lambda f, ram: seen.append((f, int(ram[MODE[g.name]])))
    boot_to_select(g)
    g.hook = None
    return g.save(), rle(seen)


# ---------------------------------------------------------------- input plans
class Plan:
    def __init__(self, text, wins, rounds=lambda: 0, fight=lambda: 0):
        self.segs = []
        for tok in text.split():
            mode, _, cond = tok.partition(":")
            self.segs.append((mode, cond))
        self.i = 0
        self.seg_rf = 0
        self.wins = wins  # a function () -> (p1 wins, p2 wins)
        self.rounds = rounds
        self.fight = fight
        self.rng = 12345

    def done(self, cond, rf):
        if not cond:
            return False
        a, b = self.wins()
        k, n = cond[0], int(cond[1:])
        return {"a": a >= n, "b": b >= n, "w": a + b >= n, "f": rf >= n, "r": self.rounds() >= n, "s": self.fight() >= n}[k]

    def mode(self, rf):
        while self.i < len(self.segs) - 1 and self.done(self.segs[self.i][1], rf):
            self.i += 1
            self.seg_rf = rf
        return self.segs[self.i][0]

    def held(self, rf):
        m = self.mode(rf)
        if m in ("I", "DK", "DK1", "DK2", "KP") or m.startswith("EQ"):
            return set()
        if m == "W":  # both players walk to and fro in place now and then, never hitting
            return {(p, B["left"] if (rf // 30) % 2 else B["right"]) for p in (0, 1)}
        if m in ("A1", "A2", "X"):
            out = set()
            for side in ((0,) if m == "A1" else (1,) if m == "A2" else (0, 1)):
                fwd = B["right"] if side == 0 else B["left"]
                t = rf % 60
                if t < 36:
                    out.add((side, fwd))
                elif t in range(36, 39) or t in range(44, 47) or t in range(52, 55):
                    out.add((side, B["b1"] if t < 52 else B["b4"]))
            return out
        if m in ("K1", "K2", "K12"):
            u = rf - self.seg_rf  # the app's CoinPilot (GameSession.cpp): coins at 1-4 and 9-12, START at 26-30
            out = set()
            for side in ((0,) if m == "K1" else (1,) if m == "K2" else (0, 1)):
                if 1 <= u <= 4 or 9 <= u <= 12:
                    out.add((side, B["coin"]))
                if 26 <= u <= 30:
                    out.add((side, B["start"]))
            return out
        if m in ("S", "C", "SC"):
            out = set()
            t = rf % 40
            if t < 4:
                if "S" in m:
                    out |= {(0, B["start"]), (1, B["start"])}
                if "C" in m:
                    out |= {(0, B["coin"]), (1, B["coin"])}
            return out
        if m == "M":
            out = set()
            self.rng = (self.rng * 1103515245 + 12345) & 0x7FFFFFFF
            r = self.rng
            for side in (0, 1):
                for k, b in enumerate(["up", "down", "left", "right", "b1", "b2", "b3", "b4", "b5", "b6"]):
                    if (r >> (k + side * 5)) & 3 == 0 and (r >> 20) & 1:
                        out.add((side, B[b]))
            return out
        raise SystemExit("unknown plan mode " + m)


# ---------------------------------------------------------------- recording: the quiet bytes' timelines
class Rec:
    def __init__(self, n=NRAM, limit=150):
        self.prev = None
        self.noisy = np.zeros(n, bool)
        self.chg = np.zeros(n, np.int32)
        self.log = []
        self.limit = limit
        self.first = None

    def add(self, f, cur):
        if self.prev is None:
            self.prev = cur.copy()
            self.first = cur.copy()
            self.f0 = f
            return
        d = np.nonzero((cur != self.prev) & ~self.noisy)[0]
        if d.size:
            self.chg[d] += 1
            self.log.append((f, d.astype(np.uint32), cur[d].copy()))
            self.prev[d] = cur[d]
        if (f - self.f0) % 400 == 0:
            self.noisy |= self.chg > self.limit

    def timelines(self):
        quiet = (~self.noisy) & (self.chg > 0)
        tl = {}
        for f, idx, val in self.log:
            sel = quiet[idx]
            for a, v in zip(idx[sel].tolist(), val[sel].tolist()):
                tl.setdefault(a, []).append((f, v))
        return {a: (int(self.first[a]), t) for a, t in tl.items()}


# ---------------------------------------------------------------- a run
def contact_sheet(files, out, cols=4, scale=2):
    from PIL import Image, ImageDraw
    ims = []
    for fn, label in files:
        im = Image.open(fn)
        im = im.resize((im.width // scale, im.height // scale))
        d = ImageDraw.Draw(im)
        d.rectangle([0, 0, 60, 11], fill=(0, 0, 0))
        d.text((2, 0), label, fill=(255, 255, 0))
        ims.append(im)
    if not ims:
        return
    w, h = ims[0].size
    rows = (len(ims) + cols - 1) // cols
    sheet = Image.new("RGB", (w * cols, h * rows))
    for i, im in enumerate(ims):
        sheet.paste(im, ((i % cols) * w, (i // cols) * h))
    sheet.save(out)


def rle(seq):
    out = []
    for f, v in seq:
        if not out or out[-1][1] != v:
            out.append((f, v))
    return out


def run_one(g, sel, a, work):
    out = os.path.join(work, a.tag)
    os.makedirs(out, exist_ok=True)
    if g.load(sel):
        raise SystemExit("state load failed")
    r1, r2 = ROUND[a.set]
    ma = MODE[a.set]
    rec = Rec() if a.rec else None
    pre = []  # (frame, mode) during the picks: the select screen

    def hook(f, ram):
        pre.append((f, int(ram[ma])))
        if rec:
            rec.add(f, ram)

    g.hook = hook
    pick(g, a.p1.split(",") if a.p1 else [], a.p2.split(",") if a.p2 else [], a.jitter)
    g.hook = None

    def counters(ram):
        x, y = int(ram[r1]), int(ram[r2])
        return (x if x <= 3 else 0), (y if y <= 3 else 0)

    cur = {"w": (0, 0), "r": 0, "s": 0}
    plan = Plan(a.plan, lambda: cur["w"], lambda: cur["r"], lambda: cur["s"])
    poked = set()
    start = g.frame
    pre = [(f - start, v) for f, v in pre]
    ctr_log, mode_log, shots = [], [], []
    win = [int(x) for x in a.window.split("-")] if a.window else None
    watch = list(getattr(a, "watch", [])) + list(EXTRA.get(a.set, ())) + list(PFLAG[a.set])
    wlog = {w: [] for w in watch}
    fz = None
    fought = False
    last = lastm = None
    sign_run = 0
    t0 = time.time()
    n = 0
    for rf in range(a.frames):
        held = plan.held(rf)
        pm = plan.mode(rf)
        ram_now = g.ram()
        if pm == "KP" and plan.i not in poked:  # write the health bytes' own values back (a no-op for the game)
            poked.add(plan.i)
            for addr in HEALTH[a.set]:
                g.poke(addr, int(ram_now[addr]))
        if (pm in ("DK", "DK1", "DK2") or pm.startswith("EQ")) and plan.i not in poked:
            poked.add(plan.i)
            print(f"   {pm}: health bytes written at run+{rf} (fight running {cur['s']} frames)")
            for side, addr in enumerate(HEALTH[a.set]):
                if pm in ("DK",) or pm.startswith("EQ") or pm == f"DK{side + 1}":
                    g.poke(addr, (int(pm[2:]) if pm[2:] else 100) if pm.startswith("EQ") else 0)
        draw = 1 if (a.shots and rf % a.shots == 0 and (not win or win[0] <= rf <= win[1])) else 0
        g.step(held, draw)
        ram = g.ram()
        if rec:
            rec.add(g.frame, ram)
        cur["w"] = counters(ram)
        m = int(ram[ma])
        cur["s"] = cur["s"] + 1 if m == 2 else 0
        raw = (int(ram[r1]), int(ram[r2]), int(ram[BATTLE[a.set]]))
        if raw != last:
            ctr_log.append((rf, raw))
            last = raw
        for w in watch:
            if not wlog[w] or wlog[w][-1][1] != int(ram[w]):
                wlog[w].append((rf, int(ram[w])))
        fought = fought or m == 2
        if fought and fz is None and all(int(ram[w]) == 0 for w in PFLAG[a.set]):
            fz = rf
        if m != lastm:
            mode_log.append((rf, m))
            if m == 5:
                cur["r"] += 1
            lastm = m
        if draw:
            fn = os.path.join(out, f"s{rf:06d}.png")
            g.png(fn)
            shots.append((fn, f"{rf} M{m} {raw[0]}-{raw[1]}"))
        n = rf + 1
        sign_run = sign_run + 1 if m in SIGN else 0
        if a.stop and sign_run >= a.stop:
            break
    wall = time.time() - t0
    if rec:
        with open(os.path.join(out, "rec.pkl"), "wb") as f:
            pickle.dump({"set": a.set, "start": start, "frames": n, "tl": rec.timelines(), "plan": a.plan,
                         "ctr": ctr_log}, f)
    for k in range(0, len(shots), 12):
        contact_sheet(shots[k:k + 12], os.path.join(out, f"sheet-{k // 12}.png"))
    for fn, _ in shots:
        os.remove(fn)
    # ---- what the sign did
    fight = next((r for r, v in mode_log if v == 2), None)
    first = next((r for r, v in mode_log if v in SIGN and r >= 0), None)
    hold = 0
    if first is not None:
        mm = dict(mode_log)
        v = None
        for rf in range(first, n):
            if rf in mm:
                v = mm[rf]
            if v in SIGN:
                hold += 1
            else:
                break
    pre_sign = [f for f, v in pre if v in SIGN]
    two = next((rf for rf, raw in ctr_log if raw[0] == 2 or raw[1] == 2), None)
    # MK1's true (cumulative) round wins: the first frame one of them reads 2
    two_cum = min((r for w in EXTRA.get(a.set, ()) for r, v in wlog[w] if v == 2), default=None)
    res = {"set": a.set, "tag": a.tag, "plan": a.plan, "frames_run": n, "wall": round(wall, 1), "fight_start": fight,
           "sign_first": first, "sign_hold": hold, "ended_in_sign": first is not None and first + hold >= n,
           "sign_in_select": len(pre_sign), "flags_zero_at": fz, "two_wins_cum_at": two_cum, "two_wins_at": two, "counters": ctr_log, "modes": mode_log,
           "pre_modes": rle(pre)}
    with open(os.path.join(out, "result.json"), "w") as f:
        json.dump(res, f)
    mtxt = " ".join(f"{r}:{v}" for r, v in mode_log)
    ctxt = " ".join(f"{rf}:{raw[0]}/{raw[1]}" for rf, raw in ctr_log)
    print(f"[{a.set}/{a.tag}] plan '{a.plan}' ran {n} frames ({wall:.0f} s) jitter={a.jitter} p1={a.p1} p2={a.p2}")
    print(f"   select-screen modes {rle(pre)}")
    print(f"   counters {ctxt}")
    print(f"   modes {mtxt}")
    for w in watch:
        print(f"   watch {w:#x}: " + " ".join(f"{r}:{v}" for r, v in wlog[w]))
    print(f"   sign {sorted(SIGN)} first at run+{first}, holds {hold} frames"
          f"{' (to the end of the run)' if res['ended_in_sign'] else ''}; two wins at {two}"
          f"{'; gap ' + str(first - two) if (first is not None and two is not None) else ''}"
          f"{'; cumulative wins (MK1) reach 2 at ' + str(two_cum) if two_cum is not None else ''}; "
          f"both player flags {[hex(x) for x in PFLAG[a.set]]} first 0 at run+{fz}")
    return res


class Spec:
    """one scenario: tag|plan|frames|jitter|p1 moves|p2 moves|shot interval|stop|shot window lo-hi  (trailing fields may be left out)"""
    def __init__(self, text, set_name, rec=False):
        self.rec = rec
        f = text.split("|") + [""] * 9
        self.set = set_name
        self.tag = f[0]
        self.plan = f[1]
        self.frames = int(f[2] or 20000)
        self.jitter = int(f[3] or 0)
        self.p1 = f[4]
        self.p2 = f[5]
        self.shots = int(f[6] or 0)
        self.window = f[8] if len(f) > 8 else ""  # "lo-hi": take the shots only for run frames lo..hi
        self.stop = int(f[7] or 1500)  # frames to go on after the sign has stood (draws), 0 = never stop early


# the standard scenarios: (spec, expectation); a draw must end in the sign, a win must not reach it for 1200 frames
MAIN = [
    ("draw0a|I|8000", "draw"),
    ("draw0b|I|8000|37|right|left,left", "draw"),
    ("draw0c|I|8000|91|down,right|down", "draw"),
    ("draw10a|A1:r1 I|12000", "draw"),  # p1 won round 1, round 2 a draw
    ("draw01a|A2:r1 I|12000|13|right|down,down", "draw"),
    ("draw11a|A1:r1 A2:r2 I|14000|5|down|right", "draw"),  # 1-1, round 3 a draw
    ("draw11b|A2:r1 A1:r2 I|14000|60|left|left,right", "draw"),
    ("tl420a|A1:f420 I|9000|3", "draw"),  # round 1 timed out with player 1 ahead (a normal win), round 2 a draw
    ("tl420b|A2:f420 I|9000|44|right|", "draw"),
    ("win1a|A1:a2 I|4500", "win"),  # 2-0
    ("win2a|A2:b2 I|4500|29|right,right|down", "win"),
    ("win21|A2:r1 A1:r3 I|7000|17|down|down,down", "win"),  # p1 loses round 1, wins 2 and 3
    ("win121|A1:r1 A2:r2 A1:r3 I|9000|50|left,down|right", "win"),  # p1 wins 1 and 3 (MK1's streak counter reads 1)
    ("win212|A2:r1 A1:r2 A2:r3 I|9000|8|right|left", "win"),
]


# draws that are not both-players-idle: a timeout with equal damaged health, and a double KO (both health bytes
# written 0 in the same frame); the game calls it a DRAW and replays the round, up to the 5th round
_REPLAYS = " ".join(f"I:s300 DK:r{k}" for k in range(1, 7))
DRAWS = [
    ("dko1|I:s300 DK I|5200", "info"),  # double KO in round 1, round 2 idle
    ("dko2|I:s300 DK2 I|1500", "info"),  # only player 2's health 0: an ordinary KO (control)
    ("eq100|I:s300 EQ100 I|9000", "info"),  # both health 100 at the timeout
    ("eq166|I:s300 EQ166 I|5200", "info"),  # both full: same as idle, the game ends
    ("dkrep|" + _REPLAYS + " I|30000", "info"),  # a double KO in every round: the 5th ends the game
    ("dkwin|I:s300 DK:r1 A1:a2 I|7000", "info"),  # draw, then p1 wins two rounds
    ("w1dr|A1:r1 " + " ".join(f"I:s300 DK:r{k}" for k in range(2, 7)) + " I|40000", "info"),  # 1-0 then draws
]


def end_specs(first):
    """what a player's buttons do to the sign: START presses (the app's CoinPilot pattern), start+coin, random mashing,
    around the moment the sign appears (first = run frame of the sign in a plain draw)"""
    out = []
    n = first + 1700
    for off in (-70, -40, -26, -10, 0, 10, 40, 100, 500):
        out.append((f"k{off}|I:f{first + off} K1|{n}", "press"))
    for off in (-60, 0, 100):
        out.append((f"sc{off}|I:f{first + off} SC|{n}", "press"))
        out.append((f"ms{off}|I:f{first + off} M|{n}", "press"))
    out.append(("long|I|45000||||0|0", "draw"))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dll", required=True, help="a COPY of arcade_fbneo.dll")
    ap.add_argument("--roms", required=True)
    ap.add_argument("--work", required=True, help="scratch folder (nvram, pictures, results); delete it afterwards")
    ap.add_argument("--watch", default="", help="more RAM offsets (hex, comma separated) whose changes are listed")
    ap.add_argument("--rec", action="store_true", help="keep every quiet byte's timeline (rec.pkl) for mining")
    ap.add_argument("--suite", choices=["main", "end", "draws", "all"], default="", help="the standard scenarios")
    ap.add_argument("set")
    ap.add_argument("specs", nargs="*", help="tag|plan|frames|jitter|p1 moves|p2 moves|shot interval|stop|shot window")
    a = ap.parse_args()
    os.makedirs(a.work, exist_ok=True)
    g = Game(a.dll, a.roms, a.work, a.set)
    t0 = time.time()
    sel, boot_modes = at_select(g)
    print(f"{a.set}: booted and joined in {time.time() - t0:.1f} s; mode byte {MODE[a.set]:#x} changes during the boot "
          f"and join (frame:value): " + " ".join(f"{f}:{v}" for f, v in boot_modes))
    todo = [(t, "") for t in a.specs]
    if a.suite in ("main", "all"):
        todo += MAIN
    if a.suite in ("draws", "all"):
        todo += DRAWS
    if a.suite in ("end", "all"):
        probe = Spec("probe|I|8000|0|||0|0", a.set)
        probe.watch = []
        first = run_one(g, sel, probe, a.work)["sign_first"]
        todo += end_specs(first)
    table = []
    for text, expect in todo:
        sp = Spec(text, a.set, a.rec)
        sp.watch = [int(x, 16) for x in a.watch.split(",") if x]
        res = run_one(g, sel, sp, a.work)
        first, two = res["sign_first"], res["two_wins_at"]
        two = two if res["two_wins_cum_at"] is None else min(x for x in (two, res["two_wins_cum_at"]) if x is not None)
        if expect == "draw":
            ok = first is not None and res["sign_in_select"] == 0
        elif expect == "win":
            ok = two is not None and (first is None or first >= two + 1200)
        else:
            ok = True  # "press" / "info": just listed
        table.append((sp.tag, expect, ok, first, res["sign_hold"], two, res["flags_zero_at"]))
    if a.suite:
        print(f"\n==== {a.set}: sign {sorted(SIGN)} in the mode byte {MODE[a.set]:#x}")
        print("tag        expect  ok    sign at run+  held   2 wins at   both flags 0 at")
        for tag, expect, ok, first, hold, two, fz in table:
            print(f"{tag:10s} {expect:6s} {'ok' if ok else 'FAIL':5s} {str(first):12s} {hold:5d}  {str(two):10s} {fz}")


if __name__ == "__main__":
    main()
