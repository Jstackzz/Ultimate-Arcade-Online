# The end sign of a match nobody won, in RAM (umk3, mk3, mk2, mk)

What the app reads (`kModeRam` in `app/src/GameSession.cpp`, P17) and how it was found; the probe is `tools/py/p17_probe.py`.
The research was done on 2026-12-18 with the core's DLL driven from Python (nothing online).

Method: `arcade_fbneo.dll` (a copy) driven from Python (ctypes), the app's own JoinPilot boot, scripted inputs,
"All RAM" read every frame with `FBHeadlessReadAchievementMemory`. Frame numbers are "run+N":
N frames after both fighters were picked (the first frame of the plan). The runs are deterministic (the same plan
twice gives the same timeline). Reusable probe: `tools/py/p17_probe.py` (`python -I p17_probe.py --help`).

## 1. Answer in one paragraph

Every game has a mode byte of its own, the game's main state variable (not a timer). Values seen: 4 or 13 or 9 or 7
(join / select / versus), 6 then 7 (round starting), **2 (fight running)**, 5 (round over), 3 (post-match, continue
screen), **11 (game over)**, **19 (enter-a-code screen, umk3 and mk3 only)**, **1 (attract)**, 20 (umk3 only, credit
shown in attract). The sign is **mode byte in {11, 19, 1} after a fight has been seen (mode 2 at least once since
the select screen)**. It is reached after every draw I could make, it never showed during a round or on the select
screen in any run of the final pass or the earlier exploratory runs, and it is not reached by a normal win (the winner's next fight comes first).

| Game | Mode byte (All RAM offset) | Fight | Round over | Post-match | Game over | Code screen | Attract |
|------|-----------------------------|-------|-----------|-----------|-----------|-------------|---------|
| umk3 | **0xC12C** (byte) | 2 | 5 | 3 | 11 | 19 | 1 |
| mk3  | **0xC12C** (byte) | 2 | 5 | 3 | 11 | 19 | 1 |
| mk2  | **0xC03A** (byte) | 2 | 5 | 3 | 11 | none | 1 |
| mk   | **0xA232** (byte) | 2 | 5 | 3 | 11 | none | 1 |

Secondary sign, same frame as the mode byte (both are 0 = "player out"): the two player flags umk3 0xC134 / 0xC2AA,
mk3 0xC130 / 0xC2A6, mk2 0xC03E / 0xC1B8, mk 0xA240 / 0xA29C. Flag values: 3 attract, 4 joined, 1 fighting, 2 on the
continue screen, 0 out. Both 0 first happened on the same frame as the mode byte entering 11 in every draw run. Use
the mode byte as the main sign and the flags only as a cross-check (the flags are 0/0 also in demo fights, so they
need the same "fight seen" latch).

The mode byte was found empirically (pattern of its value sequence is identical in every run of a game, and the same
sequence of values in all four games); it is not from a source listing. Treat the addresses as per ROM set (the
four MAME zips in Desktop\UMKL).

## 2. A drawn match, per game

"Idle" draw = both players stand still, every round times out at full health. Counters are the ones in `kRoundRam`
(umk3 0xC462/0xC464, mk3 0xC458/0xC45A, mk2 0xC36E/0xC370, mk 0xA264/0xA2C0).

What the game does with a draw (the same in all four games, 14 scenarios each, see section 8):

* Timeout, both at FULL health (nobody was hit): the match is over at once, no round replay, no counter change.
  Mode goes 2 -> 11 (umk3, mk3, mk2: 11 appears in the same frame the timer reaches 0; mk: 5 then 11 80 frames later).
  This holds in round 1, at 1-0 and at 1-1 (the counters stay 1-0 or 1-1 for the whole rest of the run).
* Timeout (or double KO), both at the same DAMAGED health: the round is "drawn": the banner says DRAW, mode 5, counters
  unchanged, then 6, 7, 2 and the round is replayed ("ROUND 2" shown again, round numbers do not advance). The 5th
  drawn round in a match goes to game over at once (mode 11 in the same frame as the last KO or timeout, no 5).
  Measured with my own health pokes (section 5), not by hand-played fights; see the gaps.
* A timeout with one player ahead gives that player the round (counter +1 about 80 frames after the timer reaches 0,
  mode 5) and is not a draw. Tested with A1 hitting for 420 frames and then idling.

| Game | Counters during a drawn match | Fight start (mode 2) | Sign (mode 11) | Mode 19 | Mode 1 | Frames after the drawn round started |
|------|-------------------------------|----------------------|----------------|---------|--------|----------|
| umk3 | 0/0 the whole time (stale 1/0, 1/1 if it was 1-0 or 1-1 before the draw) | run+288 | run+3555 | run+3589 (34 frames after 11) | run+4405 | 3267 (timer 99 -> 0), 0 after the timeout |
| mk3  | the same | run+290 | run+3557 | run+3592 (35 frames) | run+4412 | 3267, 0 after the timeout |
| mk2  | the same | run+252 | run+3519 | none | run+4016 (11 lasts 497 frames) | 3267, 0 after the timeout |
| mk   | the same, plus cumulative 0xA266/0xA2C2 0/0 | run+210 | run+3557 (mode 5 at run+3477, "TIME'S UP", then 80 frames to 11) | none | run+4561 (11 lasts 1004 frames) | 3267 to mode 5, 3347 to 11 |

* How long the sign stands: mode 11 alone 34 / 35 / 497 / 1004 frames (umk3 / mk3 / mk2 / mk), then 19 (816 and 820
  frames in umk3 and mk3), then 1. The union {11, 19, 1} stays true for the rest of the run: 41,443 to 41,481 frames
  in the 45,000 frame "long" run of each game (through the attract loop, demo fights included: the byte stays 1 in a
  demo fight). So "11 alone" is not stable for 30 frames in the short cases only if a START press cuts it (section 6);
  the union is.
* Draw after a round win: A1 wins round 1 then idles: counters 1/0 for the whole draw, sign at run+4405 (umk3), 4386
  (mk3), 4373 (mk2), 4495 (mk). P2 wins round 1: 0/1, sign at 4479 / 4401 / 4555 / 4555. 1-1 then idle: counters 1/1,
  sign at 5318 / 5272 / 5333 / 5515 (and 5306 / 5270 / 5274 / 5341 with the other order).
* After a drawn match the old counters are NOT cleared when the sign appears (umk3 clears them at the first attract
  demo fight, about run+8334). So after a draw the app sees the stale counters (0/0, 1/0, 1/1) and mode 11; it must
  not wait for the counters.
* What the screen shows. umk3 and mk3: fade to black for about 34 frames (mode 11), then the black "GAME OVER / ENTER
  AN ULTIMATE KOMBAT KODE" countdown screen (19), then the attract loop (AAMA advisory, title, winning streaks,
  character stories, demo fights with "INSERT COIN"). mk2: fade to black, then the purple "GAME OVER" screen for
  about 500 frames, then the story-text attract. mk: "TIME'S UP" over the arena, then the dungeon "GAME OVER" screen
  for about 1000 frames, then the winning-streaks screen. In a replayed draw round (umk3 looked at in pictures):
  "TIME IS UP" then "DRAW" over the arena, a black frame, "ROUND 2", "FIGHT!".
* Evidence: `draw0a/b/c` (three runs with different fighters and different button jitter) + `draw10a`, `draw01a`,
  `draw11a`, `draw11b` + `tl420a/b` + `long`: every one reached the sign in all four games. 12 draw runs per game in
  the standard suite plus 7 pokes plus 20 START/coin variants, all with the same sign; no run ever had {11,19,1}
  while mode 2 was running, and none on the select screen after the first select (the select screen is 4,13,9 in
  umk3/mk3, 4,13 in mk2, 4,13,7 in mk).

## 3. A normal win, per game

Counter = the app's `readResult` counter (umk3 0xC462 and so on), "A1:a2" = player 1 attacks until the counter reads 2.

| Game | counter reaches 2 | mode 5 (round over) | mode 3 (continue screen) | sign |
|------|-------------------|---------------------|--------------------------|------|
| umk3 | run+1603 | +168 frames (run+1771) | +408 (run+2011) | none within 2900 frames; the winner's next fight is a ladder fight (mode 6, 7, 2 at run+3971..4068); sign only 4360 to 6300 frames later and only if the winner then loses and the continue expires |
| mk3  | run+1602 | +168 | +429 | same, none |
| mk2  | run+1604 | +168 | +478 | same, none |
| mk   | cumulative 0xA266 reaches 2 at run+1610; the old counter 0xA264 reaches 2 only at run+1817 | mode 5 at run+1671 (61 after the cumulative counter) | run+1978 (368 after) | none; later fight again; sign about 4200 to 4400 frames after the win |

* For a 2-1 win (W-L-W, `win121`, `win212`) the gaps are shorter and vary: counter 2 -> mode 5 about 47 to 108
  frames, -> mode 3 about 287 to 478 frames. Sign gap from the counter reaching 2: umk3 `win121` 6044 and `win212`
  6283, mk3 5253 and 5120, mk2 4360 and 4377, mk 4204 (cumulative counter 2 at run+2691, sign at 6895; 3996 counted from the streak counter) and 4266 / 4412 in `win121` / `win212`. These "signs" belong to the NEXT
  game (the winner played on against the CPU and the continue ran out), not to the match that was won, so for a
  normal match the app should simply report the win and stop reading.
* So the sign does NOT fire inside the 30 frames after a normal win. It cannot be confused with a win in the same
  match. Tested: in no win run did the sign appear before the match winner's counter reached 2.
* Screen after a normal win in umk3: "<fighter> WINS", then the "KREDITS: 1 / PLAYER 2 - 2 KREDITS TO KONTINUE"
  countdown (mode 3), then the CHOOSE YOUR DESTINY ladder against the CPU.
* Careful for later: the round counters of the winner are NOT reset between consecutive fights (umk3 `mashB`: P2 won
  0-2, then the next ladder fight against the CPU ran with the stale 0xC464 = 2, P1 slot counter rose 1, 2: counters
  read 2/2 with mode 5 at run+11708). Harmless while the app stops after the first match, but a 2/2 pair would never
  satisfy "a player has 2 and more than the other".

## 4. MK1 (mk) counters in detail

0xA264 / 0xA2C0 are NOT cumulative round wins: they are win STREAKS, and a player that just lost a round gets 255.

| What happened | 0xA264 / 0xA2C0 | cumulative 0xA266 / 0xA2C2 |
|---------------|-----------------|----------------------------|
| start | 0 / 0 | 0 / 0 |
| draw round (timeout, equal), idle, full health | unchanged (0 / 0) and the match ends | 0 / 0 |
| whole drawn match (all variants above) | 0 / 0 for the whole match | 0 / 0 |
| 1-0 then a draw (draw10a) | 1 / 255 stays until the attract demo starts (about run+7816) | 1 / 0 |
| P1 wins R1, P2 has 0 (no one else wins) | 1 / 255 (after the animation, 80 frames after the KO) | 1 / 0 (at the KO) |
| P1 wins R1 and R2 (2-0) | 1/255 then 2/255 (run+1817 in `win1a`) | 2 at run+1610 |
| W-L-W (P1, P2, P1; `win121`) | **1 / 255, then 255 / 1, then 1 / 255: never 2 for P1**, the app never sees a win | **2 / 1 at the KO of round 3 (run+2512)** |
| L-W-W (P2, P1, P1; `win21`) | 255/1, 1/255, 2/255 | 2 at run+2691 |
| equal damaged draw (my poke, section 5) | both **255 / 255** after round 1 (no win, round replayed, run+3557) | 0 / 0 |

* The streak counters reset to 0/0 when the post-match screen (mode 3) arrives, about 161 frames after the last
  round. The cumulative counters reset at mode 3 as well. Both are per-match.
* Bug the app has today for MK1: with W-L-W or L-W-L (a 2-1 match) the streak counter at 0xA264 / 0xA2C0 never shows
  2, so `readResult` never reports the match. The cumulative bytes 0xA266 (P1) and 0xA2C2 (P2) show 2 correctly (they
  rise at the KO, 61 frames before mode 5; after a timeout win they rise at timeout+80). Suggested for MK1: read
  0xA266 / 0xA2C2 as the win counters (verify offsets again in a second ROM dump before trusting them).
* Other games' counters are cumulative: W-L-W reads 1/0, 1/1, 2/1 correctly in umk3, mk3 and mk2.

## 5. Double KO and equal-but-damaged timeouts

Two players pressing buttons symmetrically never gave a double KO: player 1's hit always resolves first (mirror match
with P2 cursor 7 left, plan `X`). So I wrote the health bytes directly (`FBHeadlessWriteAchievementMemory(offset,
value, size)`; the value is passed by value, not a pointer). Health bytes found by diffing a one-sided fight (full
health 166 in umk3 and mk3, 161 in mk2 and mk): umk3 0xC14C / 0xC2C2, mk3 0xC148 / 0xC2BE, mk2 0xC05E / 0xC1D8, mk
0xA260 / 0xA2BC.

| Scenario | umk3 | mk3 | mk2 | mk |
|----------|------|-----|-----|----|
| P2 health = 0 at 300 fight frames (control) | P1 gets the round at once, counters 1/0, mode 5 | same | same | the poke does NOT KO in mk (no mode 5 within 1500 frames) |
| both health = 0 (double KO), then idle | mode 5 at run+588, counters 0/0 unchanged, DRAW banner, round replayed (6, 7, 2 at run+788), the replayed idle round times out at full health, sign 11 at run+4055 (3267 after the new round started), 19 at 4089, 1 at 4905 | 11 at 4060 | 11 at 4012 (no 19) | n/a (poke is not a KO) |
| double KO in every round | 5 drawn rounds: mode 5 at 588, 1088, 1588, 2088 then 11 at 2588 straight | 11 at 2602 | 11 at 2524 | 5th: mode 5 at 17649, 11 at 17729 |
| both health = 100 at the timeout (equal, damaged) | round replayed (mode 5 at 3635, then 6, 7, 2), second round idle at full health: sign at 7102 | 7107 | 7059 | mode 5 at 3477, counters 255/255 at 3557, round replayed, sign at 7100 |
| both health = 166 (full) | same as idle: sign at 3555 | 3557 | (161 is the max: 166 in mk2/mk is an invalid value, ignore) | (ignore) |
| health poked 0 in round 1 (mk: not a KO, see gaps), then P1 wins two rounds (`dkwin`) | counters 1/0, 2/0, 2/0 at mode 3 | 1/0, 2/0 | 1/0, 2/0 | 0xA266 reaches 2 at run+5150 |
| 1-0, then 4 double-KO rounds | 4th drawn round goes to 11 at run+2938 (counters stay 1/0) | 2928 | 2885 | 15124 (mk: round + 80) |

Result: a double KO (or an equal damaged timeout) is a drawn ROUND: no counter changes (MK1 shows 255/255), the round is
replayed, and the match goes to game over when the 5th round of the match is drawn, or at the first drawn round with
full health. So a match of draws always ends in the sign, but it can take up to 5 rounds: the sign is the only one
that is the same in both draw types. For the app: the counters show no win for either player until the sign.

## 6. Does a player's START or a coin cut the sign short? (hold-time hazard)

Short answer: yes, in a narrow window, and the app itself can do it. The app's CoinPilot turns a START press into
coin pulses at t=1..4 and 9..12 and then START at t=26..30 (a real START lands about 26 frames after it is pressed).
In the draw runs (`K1`) a single START press at offset `o` frames from the first sign frame:

* umk3 and mk3: hold of the sign (mode 11 or 19 or 1) = 1 frame at o = -26, 17 at -10, 27 at 0, no cut at o >= +10.
  After the cut mode 11 goes to 20 (umk3) or 4 (mk3) and stays out of {11,19,1}.
* mk2: mode 11 lasts 497 frames, so every press in [-26, about +470] cuts it: hold 1 at -26, 17 at -10, 27 at 0,
  37 at +10, 67 at +40, 127 at +100, 528 at +500 (no cut after the natural end). After the cut: mode 4 (join).
* mk: the same shape; hold 4 at -26, 16 at -10, 27 at 0, 37 at +10, 68 at +40, 128 at +100, 527 at +500. After the
  cut: mode 4.
* Start plus coin (plan `SC`, a player who had a credit banked) cuts it faster: held 6 / 4 / 2 / 4 frames when pressed
  60 frames before the draw, 853 / 906 / 42 / 45 frames when pressed at the sign (umk3 / mk3 / mk2 / mk).
* Random mashing of all buttons (plan `M`) never cut the sign (1500 frames held in all three timings).
* So "the sign holds at least 30 frames" is NOT safe if a player presses START from 26 frames before the game over up to
  the point the screen would end (mk2 about 470 frames, mk about 1000, umk3 and mk3: no cut at +10, I did not measure between 0 and +10). Players do this: a person
  who sees "GAME OVER" and presses START.
* Mitigation (pick one or both): (a) latch the sign on the first frame mode is in {11,19,1} after a fight was seen
  (the sign never appeared falsely, so one frame at confirmed state is enough, which is the same frame on both PCs);
  (b) treat "fight seen, then mode in {4, 20} before any 2 wins" as the same event (that is what a cut looks like).

## 7. The rule (implemented in `GameSession::readResult`; the numbering below is the research's)

1. Keep a per-session latch `fightSeen`: set when the mode byte equals 2 for 30 frames in a row (after the select
   screen), not before. At boot the byte is 1 (attract) from about frame 153 and (umk3) 20 at about 1709; the sign set
   is true then, so the latch is needed for any spectator or a session that starts early.
2. Draw sign: `fightSeen && mode in {11, 19, 1}` and neither player has a confirmed win (for MK1 use cumulative
   0xA266 / 0xA2C2 for wins, not 0xA264 / 0xA2C0). Latch it when seen on a confirmed frame (see section 6).
3. Cross-check: both player flags 0 on the same frame.
4. A normal win comes first (counter 2, then mode 5 about 47 to 168 frames later, mode 3 about 287 to 480 frames
   later). Do not apply the draw rule once a win is reported.
5. Optional hardening: also treat `fightSeen` then mode 4 or 20 with no result as a draw (a cut sign).
6. Do not react to mode 5 with counters unchanged: that is a drawn round (replayed) or a timeout round and not the
   end.

## 8. Evidence (number of runs that agreed)

Standard suite, each game (all four games, run twice, one run from the final copy of the script in this folder, so
no change between "found" and "confirmed"): 14 scenarios `draw0a`, `draw0b`, `draw0c`, `draw10a`, `draw01a`,
`draw11a`, `draw11b`, `tl420a`, `tl420b`, `win1a`, `win2a`, `win21`, `win121`, `win212`: every draw reached the sign
and no win did within 1200 frames of the last round (wins that show a sign are only 3996 to 6283 frames later). Plus
20 START/coin variants and a 45,000 frame `long` run per game (sign held 41,443 to 41,481 frames), 7 poke scenarios per
game, random-mash runs for all four games (30,000 frames each, two timings), and fighter picks that differ between
runs (looked at in pictures: Kitana/Scorpion, Reptile/Nightwolf and others in umk3, different pairs in the others).
No run had {11, 19, 1} during mode 2 or on the select screen. In the final pass that is 41 scenarios per game, all agreeing, on top of the exploratory runs before it (about 100 more, same result).
Wall time: about 2.5 to 2.8 minutes for the whole suite per game (the core is about 100x real time, draw=0).

## 9. Uncertainties and gaps

* The mode byte addresses and values were found by observation, not from disassembly. They are stable across fighters,
  timing and the 130+ runs, but only tested with these four ROM sets and this core build.
* No real (input-made) double KO or equal-damaged timeout: I could only make those by writing health bytes (umk3, mk3,
  mk2). MK1: the health poke does not KO (no hit applied, maybe a display copy or a different variable), so MK1 has no
  double KO result; its equal-damaged timeout result (255/255) comes from the same poke, which marks health below full.
  The conclusion "full-health draw ends the game at once, damaged draw replays up to 5 rounds" is from pokes (health
  100 and 0), not from played fights; the second part could differ if the real health, or the "someone was hit" flag,
  is a different variable.
* Draws after wins were tested at 1-0, 0-1 and 1-1 with idle rounds only (and 1-0 plus four poked draws).
* The "hold at least 30 frames" requirement fails for mode 11 alone in umk3 and mk3 (34 / 35 frames) unless the union
  {11, 19, 1} is used, and fails whenever a player presses START near the game-over (section 6). Latching is safer.
* MK1 counters 0xA264 / 0xA2C0 are not safe for 2-1 wins (the existing bug, see section 4).
* umk3 had a case (mash, `mashB`) where the winner's counter is not reset in the next ladder fight; not a draw
  problem but it affects any code that keeps reading counters after the first result.
* Netplay: I did not test a rollback session. The sign is read from confirmed frames in my runs only because the
  core was run locally with fixed inputs.

## 10. What the app does with it (and how it differs from the suggestions above)

* `fightSeen`: the mode byte 2 for 30 frames in a row (kFightFrames). The draw sign: `fightSeen`, nobody on 2 wins
  (by the counters or MK1's totals), and the mode byte in {11, 19, 1} or the cut signs {4, 20}, 30 frames in a row
  (kResultFrames, as a win's counters): then `result winner=0 draw=1 p1_rounds=a p2_rounds=b`.
* The probe's finding on MK1's counters (section 4) is handled so that nothing already read changes: the streaks
  (0xA264 / 0xA2C0) still read a match as before (a 2-0 at about 237 frames after the KO); the totals (0xA266 / 0xA2C2)
  give a drawn match's rounds, keep a won match from ever being taken for a draw, and report a win the streaks
  missed (2-1) once they have stood 240 frames on 2 (they are cleared 287 to 480 frames after the KO).
* Checked in the app: two copies standing still, in all four games, Kasual (two draws in a row, both sides the same
  line, the after-match screen says DRAW) and a UMK3 Ranked set (draws count for nobody). Not made in the app: a draw
  by a double KO or by a timeout at equal damaged health (no way to make one with buttons), a 2-1 MK1 match, a draw
  between two real PCs.
