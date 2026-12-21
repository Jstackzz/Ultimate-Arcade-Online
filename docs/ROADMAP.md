# Ultimate Arcade Online: what is done, what is next

Updated 2026-12-18. How to build, play and test is in the [README](../README.md), the toolchain in
[SETUP.md](SETUP.md).

Ultimate Arcade Online (called MK Arcade Online up to 0.1.2) plays the four arcade Mortal Kombat games (Mortal
Kombat, Mortal Kombat II, Mortal Kombat 3, Ultimate Mortal Kombat 3) from the player's own ROM sets: one
controller-driven app with menus in the spirit of *Mortal Kombat: Legacy Kollection*, rollback netplay, and online
play on the MK3D server.

## Where things are

| what | where |
|---|---|
| Code | this repository, public at [github.com/Jstackzz/Ultimate-Arcade-Online](https://github.com/Jstackzz/Ultimate-Arcade-Online) (it was `Jstackzz/UMKL`; GitHub sends the old address on), branch `main` |
| Releases | [GitHub releases](https://github.com/Jstackzz/Ultimate-Arcade-Online/releases), all pre-releases, without ROMs: 0.1.0 to 0.1.2 as `MK-Arcade-Online-<version>-windows.zip`, from 0.2.0 `Ultimate-Arcade-Online-<version>-windows.zip` |
| Server | the MK3D server, `129.80.13.245:7777`, which has the arcade games as its second product, `mkarcade` (the product's id stays, so nothing on the server changed with the new name). Its code is in the MK3D repository (`mk3d-rollback/server`, commit 84c2590); `mk3d-rollback/tools/deploy-server.ps1` deploys it |
| ROMs | never here: the players add `mk.zip`, `mk2.zip`, `mk3.zip` and `umk3.zip` (MAME or FBNeo sets) |
| Names | the app `UltimateArcade.exe`, the core `arcade_fbneo.dll`, the data `%APPDATA%\Ultimate Arcade Online`. Inside the code some first names stay: the CMake targets `MKArcade` and `mka_fbneo`, the QML module `MKArcade`, the core's `MKA_*` functions, the test variable `MKA_DATA_DIR` |

## Done

### Emulation core (`core/`, `arcade_fbneo.dll`)

- FBNeo's Midway drivers (Y-Unit, T-Unit, Wolf Unit) built on their own into a DLL with FBNeo's headless front end.
  Every MK1 to UMK3 set FBNeo has boots from the player's zips; the ROMs are found by CRC, whatever their file names.
  The two WaveNet prototypes (`umk3w`, `umk3wp`) are left out.
- Whole-machine save states in memory, for rollback.
- Deterministic: drawn and undrawn frames, a save and a load every frame, and replays from a saved state all give
  identical states (`tools/py/coretest.py`).
- Emulation was chosen over recompiling the games (2026-11-15): there is no TMS34010 recompiler, and one would still
  need the boards' full emulation to check against.

### Rollback netplay

- GekkoNet, checked on all four games: two copies at 0 frames of input delay re-ran 1,000 to 1,300 frames each
  (rollbacks up to 12 frames deep) and agreed at every confirmed checkpoint (`UltimateArcade.exe --net-test`).
- Lag, checked on one PC (2026-12-14) through `tools/py/lagproxy.py`, which delays, jitters, drops and duplicates the
  UDP packets between two copies:
  - Conditions: 0, 60, 120 and 200 ms round trip with 10 ms of jitter, and 120 ms with 1% and 3% loss, each at input
    delay 0 and 2, with the second copy started 2.5 s after the first.
  - MK2, MK3 and UMK3 agreed in all 36 runs.
  - The games slow down only past about 200 ms round trip at delay 0, and not at delay 2. Loss costs little.
  - MK1 went out of step in 2 of 12 runs, before the fix below.
- Input delay (2026-12-18): the saved setting is 0 unless the player chose another (it was 2). A match plays the
  largest of both players' settings and `autoDelayFor(rtt)`, one frame per 33 ms of round trip, less one: 0 under
  50 ms, 1 under 84, 2 under 117, 3 under 150, 4 under 184, 5 under 217. Measured with two `--net-test` copies
  through `lagproxy.py` (busy scripted inputs, `join=1`, 2,100 frames, rollbacks counted after the first 600, jitter
  2/5/10 ms at 20/60/120 ms, UMK3 and MK1, 62 runs, 6 of them with 1% loss): no tick ever ended after its frame's
  deadline (the slowest took 9.5 ms of the game's 18.3), none ran slower than the game's own rate, and both copies
  agreed at every checkpoint. What the delay changes is the depth of the rollbacks (frames re-run per rollback, both
  games and sides): 20 ms: 1 at delay 0, almost none at 1; 40 ms: 1.9 at 0, 1.0 at 1; 60 ms: 2.4 at 0, 1.2 at 1, 1.0 at
  2 (4 a second), none at 3; 90 ms: 2.2 at 1, 1.1 at 2; 120 ms: 4.0 at 0, 3.1 at 1, 2.1 at 2, 1.0 at 3, almost none at 4;
  150 ms: 2.0 at 3, 1.1 at 4; 200 ms: 2.7 at 4, 1.7 at 5. The formula's delay keeps the rollbacks at 1.0 to 1.9 frames
  deep (2 at the most) from 20 to 200 ms; at 40 ms it picks 0 and they are 1.9. A saved value is kept. Direct Connect has
  no ping to read: it plays the setting, so 0 on a fresh install.
- An online match starts both games alike: no battery RAM, then a fixed script of about 2,400 frames, run undrawn in
  about a second, joins both players. Rollback starts on the select screen, where each player picks with their own
  controller.
- The result comes from the games' own round counters in RAM (`kRoundRam`, found with `tools/py/ramscan.py`).
- Stages vary (0.2.0). Each game keeps its next versus stage in one RAM word that steps through a fixed list after
  every match. A fresh boot starts that word in the same place, so every online match was on the same stage: MK2's
  The Dead Pool. Now both games write a stage picked from the match's seed, so they agree. The seed is the server's;
  on Direct Connect the two games swap random numbers over the game port before they boot. The write happens on
  the frame the game has started (its battle number reads 1), and again once both players have joined. MK3 shows the
  stage's name on the select screen from then on. Local Versus picks a random stage at the first START and holds it
  for a second, while the game sets the word itself. Arcade keeps the game's own ladder. Only stages versus mode
  plays are picked: MK1 6, MK2 9, MK3 11, UMK3 14. UMK3's stage 2 is left out because it repeats Jade's Desert.
  `kStageRam` in `GameSession.cpp`.
- FBNeo's random numbers no longer come from the PC's clock (0.2.0). Its SDL front end seeded them with the time,
  and the MK3 and UMK3 security chip reads them. So two PCs that started a match in
  different seconds were out of step from the first frame. The core now builds that file with FBNeo's netplay
  answer, which gives a fixed seed and date (`core/CMakeLists.txt`, `scrn.cpp`). Checked with the second copy
  started 3 s after the first.
- MK1 stays in step after a rollback (0.2.0). FBNeo's driver left two of MK1's sound-board values out of the saved
  state: a countdown the game reads while it waits on the sound board, and the sound CPU's reset line. A rollback put
  back the RAM and the CPUs but kept the countdown from the frames it had run ahead, so the wait took another number
  of cycles and the two PCs drifted apart at the next coin or sound. The core now saves both (`core/CMakeLists.txt`,
  `midtunit.cpp`). Checked with the second copy started 3 s late: every checkpoint agreed, with 1,104 frames run
  again by rollbacks.
- Every input online carries the app's netplay version in bits the games never read (0.2.0 sends 1, 0.1.x sent 0).
  When the two games drift apart, a player whose opponent runs another version is told so ("The other player has an
  older version of the app ...") instead of only "out of step".

### The app (`app/`, `UltimateArcade.exe`)

- Qt Quick menus: a title screen; a carousel of the four games whose selected card plays that game's attract mode,
  blurred behind the menu; the online hub, sign-in, matchmaking, lobbies, leaderboard and Direct Connect; settings
  (DISPLAY, SOUND, CONTROLS, ONLINE, LIBRARY); an on-screen keyboard; the pause menu.
- A window for the menus and full screen for the games (0.2.0), as the MK3D launcher does. The menus open where
  they were last time, at the same size or maximized; a place that is no longer on a screen is replaced by one
  centred on the main screen. A game opens in its own top-level window (`GameWindow.qml`, with its own taskbar entry), full
  screen on the launcher's monitor or windowed with a place of its own (`display/game_window`), and the launcher stays
  usable beside it; Alt+Tab switches. A local game pauses when its window loses focus; an online match runs on. When
  a game is over its window closes and the launcher comes forward. Settings, DISPLAY has Menus (Window or Full
  screen) and Games (Full screen or Window); F11 switches the window you are in.
- SDL3 sound and controllers, the keyboard, frame pacing.
- Controllers: the face buttons are the four attacks, the triggers BLOCK for as long as they are held, the shoulder
  buttons RUN (MK3, UMK3). MK1 and MK2 have no run (their boards' sixth button is a second block that let go at
  once), so there RUN gives BLOCK (0.2.0).
- Local play: Arcade (one player) and Versus (two). START puts in two coins and joins.
- Training (0.2.0), the TRAINING tile: player 1 against a dummy, the fight kept going by writing the game's RAM after
  every frame (health, the round clock, MK3's run meter; each game's addresses in `Training.cpp`, found with
  `tools/py/ramscan.py`). The dummy stands, crouches, jumps, blocks, crouch-blocks, is a second controller, or plays
  back what was recorded (RECORD THE DUMMY); SWITCH SIDES; back to the fighter select. Offline only. `--training-test`
  checks all four games.
- Controls (0.2.0): Settings, CONTROLS remaps each player's buttons and keys (`Controls.h`; settings.ini keeps only
  what differs from the defaults). A button already in use trades places; the menus keep their own buttons.
  `--input-test` prints what each input does.
- Updates (0.2.0): at each start the app reads this repository's releases on GitHub and offers a newer one; A
  downloads its zip, checks its size and SHA-256, and a small script swaps the files once the app has closed, then
  starts the new version (`Updater.cpp`; `--update-selftest`, 51 checks). 0.2.0 is the first with it, so the first
  update it can offer is the next release.
- Arcade never picks a fighter for the player (0.2.0). Four things did, and each is fixed:
  - The select screen's own countdown picks the fighter under each cursor after 17.5 s; no timer shows. Local play
    holds that countdown, so only a player picks (`HoldSelectClock`: the countdown process's ticks, found per game).
  - The boot helper's BLOCK presses after an early START (MK1, MK2). Local play now runs the power-on undrawn, as
    online does, so they are over before the first frame shown.
  - The A or B that closed the pause menu reached the game as a punch or kick. A button held as the game takes the
    controllers now stays out of it until let go.
  - The coins' START goes out half a second late, and START with UP held is the games' random select. It now goes
    out with the stick as it was when the player pressed START.
  - Checked in MK2: the select screen was still waiting 25 s in.
- Hidden fighters unlocked the games' own way (their CMOS unlocks): Smoke in MK3; Mileena, Ermac and Classic Sub-Zero
  in UMK3. Online too, the same on both PCs.
- First start (0.1.2): on a PC that never signed in, the first PRESS START opens CREATE ACCOUNT, with I ALREADY HAVE AN
  ACCOUNT to sign in instead, as the MK3D launcher does. B (Later) skips it.
- The new name (0.2.0): the first start copies the settings, the sign-in, the games' battery RAM and the cards'
  pictures from `%APPDATA%\MK Arcade Online`, and leaves that folder as it was.
- The mouse (0.2.1): every launcher screen takes the mouse (point and click, the wheel, right click for back, the
  prompt bar's hints as buttons); a found match is declined only by holding. The game's pause menu takes clicks.
- Training's fighter select (0.2.1): the player picks their fighter, then the dummy's (0.2.0 held the select clock in
  Training too, and nothing picked for the dummy). Each game's select processes tell who has picked.
- Training while searching (0.2.1): a Ranked or Kasual search opens that game's Training; the match takes over its window.
- Full screen (0.2.1): a game window closed full screen came back without a frame and could not be made full screen
  again; Qt's hidden window state is now cleared before it opens. Alt+Enter switches like F11. Windows taking the focus
  away for a moment while the window opens no longer pauses the game.
- Run-ahead (after 0.2.1): Arcade, Versus and Training show the game 2 frames on by default (Settings, DISPLAY: Off,
  1, 2, 3; `GameSession.cpp`'s `RunAhead`: the real frame, a save, N frames more with the same inputs, the last one
  shown, a load). The games' own lag, measured with `--latency-test`, is 2 frames for a step, a crouch and the select
  screens and 3 for an attack: at 2 the first answer on the next frame and an attack a frame later, for about 3 ms of
  the 18.3 ms frame. At 3 the quicker ones lose their first frame (`--runahead-test` counts it), so 2 is the default.
  Sound, Training's dummy, the held select clock and every test's state stay the real frames'; online play, spectating
  and `kNetSync` are untouched. MK1's DAC filter, which rollback's state never kept, is saved apart for it
  (`MKA_ExtraSave`), or MK1's sound came out different. Measurements: docs/GAME-PROCESS.md.
- Keep awake (after 0.2.1): while a game's window is open or the online client is busy (any phase but idle: a search,
  a match found, played or reported, a match watched), the launcher's main thread asks Windows to keep the system and
  the display on (`KeepAwake.h`, `SetThreadExecutionState`), for both programs; the game's program never asks. Each
  switch is logged. Not checked with `powercfg /requests`, which needs an administrator.
- Crash notes (after 0.2.1): both programs install an unhandled-exception filter first thing (`CrashNote.h`; Win32
  only, on buffers prepared at start) that writes `crash.txt` (the code, module and offset, the thread, the game and
  mode, the version) and `crash.dmp` (MiniDumpNormal) in the data folder. The launcher sends the note as
  `crash_report` once signed in (at once for the game's program, at the next start for its own) and renames it after
  `crash_ack`; a server match's own crash report then stays quiet, so the server hears of it once. Release builds keep
  their PDBs, and `tools/package.ps1` copies the programs and PDBs to `build\release-<version>`. Checked on a local
  server: a launcher crash sent at the next sign-in, a game crash in a match sent at once, one CRASH line each.
- F3 reports (after 0.2.1): F3 in the game's window saves a picture of the window, the game's frame and `info.txt`
  (version, game, mode, the match's ping and rollback, display settings) to `reports\<time>` in the data folder (three
  kept); the launcher adds the end of `online.log` and of the match's `game.log`, through `report::clean()` (no IP
  addresses, no user folders), and sends it in parts as MK3D's ReportSender does (`report_file`, `report_done`,
  `report_saved`). F3 in the launcher reports its own window. Checked in a UMK3 match on a local server
  (`--online-test report_after=12 window=1`): the report saved by the server, the two players' checkpoints equal.

### Online

- Direct Connect: host, or join by address, with no server.
- On the MK3D server, with the MK3D launcher's accounts:
  - **Ranked**: sets of first to 3 wins; Elo moves once per set; each game has its leaderboard.
  - **Kasual**: rematches for as long as both players want them.
  - **Lobbies**: a 5-letter code, a password if wanted, chat.
  - **Online Practice**: a private room for two, joined by its code; no records.
- The client is the MK3D launcher's, copied: ServerClient, MatchController, UdpRendezvous (the UDP punch) and
  TunnelBridge (the relay for strict NATs and hidden addresses).
- The server keeps the two products apart: arcade players see only the arcade games, counts, lobbies and records. Live
  since 2026-11-24.
- Checked end to end on a local copy of the server, two copies of the app playing by themselves: UMK3 and MK1 Kasual,
  an MK2 ranked set, an MK3 lobby match and a UMK3 practice room. On 2026-12-14 the 0.1.2 build, on a fresh profile,
  reached the live server and opened CREATE ACCOUNT.
- **Players online and invites** (0.2.0): each game's room on the server, who is on and what they are doing (the
  app tells the server its game: `Presence.qml`), its chat, and lobby invites (a card over any screen).
- **Faster matchmaking** (0.2.0). The owner's log of the first two-PC night showed the server pairing the two at
  once; the waits were a found match nobody answered (20 s, then the server keeps the two apart for 90 s) and a
  decline (90 s more). Ranked and Kasual now accept a found match by themselves (Settings, ONLINE, on by default):
  found to playing in about 2 s. Declining is B held for a second; a search ignores presses for its first 0.75 s,
  and then only B (cancel).
- **Notes from the 3DO launcher** (2026-12-18, branch `note-cards`, after the MK3D project's HANDOFF.md; none needs a
  server change): P1 the ACCEPT / DECLINE screen for a found match (`OpponentFound.qml`, over any window, a
  held button ignored), P3 the match-found chime (`FoundSound`, SDL, once per found match), P7 the after-match screen
  in the game's own window (`AfterMatch.qml`: score, REMATCH, LEAVE, a ranked set's LEAVE SET and its Elo and rank),
  P9 invites that arrive while a game is open (`InviteAsk.qml`), P16 private matches (`lobby_create` with `duel`,
  hello's feature `duel`) and P17 draws (a match nobody won; `docs/PROTOCOL.md` of the MK3D repository 1.9). Each was run on one PC against a local copy of the
  server, two copies playing by themselves, UMK3 and MK1, Ranked and Kasual, and each screen looked at in a picture
  (`--shot`); the four games' `--net-test` stayed 5 of 5 with 0 desyncs. **Not checked**: two real PCs, real
  controllers (the held-button rule was driven by keyboard and virtual-pad events), the chime by ear, Windows'
  foreground rules for a card over a game on a second monitor, and a draw between two PCs.
- **Tournaments** (0.2.0): 8 or 16 players, single or double elimination, public or private; create, join, quick
  join, the bracket live, READY plays the match in the game window, WATCH plays one of its matches being played
  (READY while watching ends the watch first). Checked on a local server: an 8-player tournament of four app copies
  and four bots (`tools/py/arcade_tourbots.py --watch`), every copy seeing the same bracket, and the copies out of it
  watching every match between real copies to its end, each checkpoint equal to the players'.
- **Spectating and King of the Hill** (0.2.0). The players' games send their inputs and state checks to the
  server's relay (`FeedLink`; the format is `app/src/online/ArcadeFeed.h`), and a viewer's game replays them from
  the same start, comparing its state with both players' every 300 frames. A late viewer catches up at 1,200 to
  1,800 frames a second. Checked with `tools/py/spectate_test.py` in all four games: a viewer from the start and one
  40 s late equal to the players at every checkpoint; a 9-minute UMK3 match (108 checkpoints); a viewer following a
  lobby's two matches; a King of the Hill lobby of three (the winner stays, the line watches and rates). A
  tournament's match is watched with `OnlineHub::watchMatch`.
- **The first match between two PCs** (the owner, 0.1.2, MK2): it played. It showed two faults, both fixed in 0.2.0:
  every match was on The Dead Pool, and a held trigger blocked for only a moment.

### Packaging and tests

- `tools/package.ps1` makes the players' zip: the app, the core, the Qt and Visual C++ runtimes (nothing to install),
  an empty `roms` folder, a readme and the licenses. Checked unzipped on its own, with no Qt on its path.
- Test tools: `tools/py/coretest.py` (boots sets, checks replays); `--net-test` (two copies with rollback, comparing
  state hashes); `--online-test` with `tools/py/local_server.py` (whole online matches on one PC); `--shot` (presses
  menu buttons and saves pictures); `--latency-test` (a press to the screen, stage by stage); `--runahead-test` (local
  play by script at each run-ahead: its cost per tick, and the sound, states and pictures against run-ahead off);
  `tools/py/server_activity.py` (who is on the live server, before a deploy).
- Each release's programs and PDBs are kept in `build\release-<version>` (`tools/package.ps1`): what a crash note's
  offset and `crash.dmp` are read with.

### Taken out

- The Jukebox (in 0.1.1, at the owner's request). It stays out unless asked for.

## Releases

| version | commit | what changed |
|---|---|---|
| 0.1.0 | 741d170 | The first release: the four games, local play, Direct Connect, online on the MK3D server |
| 0.1.1 | c13d978 | START no longer picks a fighter (Kano) for the player: the boot helper's BLOCK presses stop at a player's first START. START puts in two coins (UMK3 needs two credits). Hidden fighters unlocked. The Jukebox taken out |
| 0.1.2 | 2bfde76 | The first start asks for an account. Nothing in the games changed, so 0.1.2 plays 0.1.1 online |
| 0.2.0 | tag `v0.2.0` | The new name, Ultimate Arcade Online. Every match on a stage of its own (not only The Dead Pool); the triggers block for as long as they are held, the bumpers run; Arcade never picks a fighter; the launcher a window and each game in a window of its own; training; remappable controls; updates from GitHub; players online, chat and invites; matches accepted automatically; tournaments; spectating and King of the Hill. MK1's sound board kept in rollback's saved states. It plays no 0.1.x version online |
| 0.2.1 | tag `v0.2.1` | Mouse support in the launcher; training's fighter select picks the dummy's fighter too (it was stuck); Training while a search runs; games open full screen every time and Alt+Enter switches; Settings pages longer than the screen scroll |
| 0.3.0 | tag `v0.3.0` | Each game in a program of its own (OBS captures it alone; a game crash leaves the launcher running); controllers only work in the program in front; less input delay: the app's own part about 15 ms shorter, run-ahead in local play (2 frames by default), online input delay 0 by default; the MK3D note's features: an ACCEPT / DECLINE screen with a chime (accepting automatically is off by default), searching on after a decline or a series, the after-match screen and invites in the game's window, private matches, draws, rank badges, a Respect leaderboard, always hiding your IP, UPnP, one copy at a time, keep awake, crash notes and F3 reports. MK1 matches won 2-1 are reported (they never were). Draws need this version on both sides |
| 0.3.1 | tag `v0.3.1` | A saved sign-in is no longer lost: only the server's word that it no longer has it (bad_token) clears it; a sign-in turned down for a moment (too many tries from the network, a server error) is tried again, and another copy signing in with the account no longer clears it either. The home screen shows whether you are signed in (it showed the saved name either way), and a click there signs in. A search asked for while the app signs in again (a dropped connection, a server restart) starts once it has, and one the dropped connection ended starts again. Plays 0.3.0 and 0.2.1 as 0.3.0 does |

0.1.0 to 0.1.2 were published on 2026-11-24 as pre-releases, 0.2.0 on 2026-12-14, 0.2.1 on 2026-12-17 and 0.3.0 on 2026-12-18, also pre-releases.

The server lets in every version from 0.1.0 and does not pair players by version. 0.1.1 changed how MK3 and UMK3
start (the hidden-fighter unlock), so 0.1.0 against a newer version stops at once in those two games. 0.2.0 changes
how every match starts, so it plays no 0.1.x version online: the match stops at once, and the 0.2.0 player is told
that the other has an older version. 0.2.1 and 0.3.0 play the same games (the netplay version is the
same), so they play each other; only a draw and an MK1 match won 2-1 need 0.3.0 on both sides: against 0.2.x the server gets one report and
closes the match as unconfirmed after 120 seconds.

## Next

The order is a suggestion. What the suggestions of 2026-12-14 add is in each item; how they held up is in the next
section.

1. **More matches between two PCs.** The first one (MK2, 0.1.2) played; still to see: the other three games, a
   ranked set, a lobby match, a player behind a strict NAT (the relay), "Hide my IP address", and how rollback feels
   at real pings. Done when both PCs finish a set and the server records the same result. Before that, on one PC:
   [clumsy](https://jagt.github.io/clumsy/) adds lag and loss to two local copies (outbound filters only; on
   loopback it counts each packet twice, so 100 ms reads as about 200), which rehearses rollback but not the UDP
   punch or the relay.
2. **Training online.** Training is offline (0.2.0). Online its switches would ride on the inputs, whose spare bits
   now carry the netplay version: the input would grow to 32 bits (a new netplay version).
3. **Sound levels**: game volume and menu volume work. Music and effects apart: MK1's are separate chips (YM2151
   for the music, a DAC and an OKI for voices and effects), so it can be split. MK2, MK3 and UMK3 play everything
   through the DCS sound board, which FBNeo mixes into one stream (`dcs2k.cpp`): splitting them means changing that
   code. Whether the boards obey DCS's per-channel volume commands (`$55AB`) is not known.
4. **Try what 0.2.0 added, between two PCs and more**: a tournament of real players (a no-show, a lost connection, a
   16-player bracket on screen, READY pressed while watching another match), King of the Hill, invites, and the
   updater against a real release (the first it can offer is the one after 0.2.0). All were checked on one PC
   against a local copy of the server, not yet on the live one.
5. **A shorter wait after a decline, on the server.** After a decline, or a found match nobody answers, the server
   keeps the two players apart for 90 s (`apart_after_decline`). Matches were accepted automatically by default in
   0.2.1, so only a deliberate decline did that; now they wait for A. A shorter wait for the arcade product is a server change: only with the
   owner's OK.
6. **Pairing by version on the server.** The games now tell another version apart in a match (above); the server
   could keep such players from being paired at all, if the hello carried the netplay version, and turn away old
   apps with the arcade product's own releases page (today `client_outdated` points to MK3D's). Server changes: only
   with the owner's OK, and a deploy restarts the server.
7. **One online client.** The copied client has drifted from MK3D's: `FeedLink`, `TunnelBridge` and
   `UdpRendezvous` are still MK3D's, `ServerClient` differs only where it must, but MK3D's `MatchController` has
   some 500 lines this copy lacks (a search held after a set, its `MenuBridge`; the after-match screen and private
   matches were added here on 2026-12-18), and 0.2.0
   added its own (automatic accepts, the spectators' feed). A library both launchers share, with hooks for what
   differs, would end the drift.
8. **GekkoNet up to date.** This copy (0d491a4, 2026-10-09) predates `gekko_rollback_stats` (rollback depth and
   stalls, worth logging in real matches), a 64 KB receive buffer (this copy's is 1 KB) and fixes for late
   spectators. MK3D uses the same copy, so both move together, with `--net-test` again. Replays with checksums are
   already in this copy: a recorded match could show the first frame that plays out differently.
9. **Out of pre-release**: a normal release once two-PC matches pass.

## The suggestions of 2026-12-14, checked

| suggestion | holds? | notes |
|---|---|---|
| Test lag with clumsy on one PC | yes | outbound filters only; loopback lag reads doubled; no NAT, so not the punch or the relay |
| Log `gekko_rollback_stats()` | yes, after an update | upstream added it on 2026-10-24, after this copy |
| GekkoNet replays carry checksums | yes | already in this copy |
| A "sync number" before frame 0, where no reply means 0.1.0 | partly | 0.1.1 and 0.1.2 can't reply either, and this GekkoNet copy reads every datagram as its own. Done instead in the inputs' spare bits (0.2.0) |
| `/releases/latest` is 404 while every release is a pre-release | yes | checked on this repository |
| `SDL_SetGamepadMapping` only for unknown pads; remapping in the app | yes | SDL 3.4 here |
| Training addresses from MAME's cheats | partly | MK3 and UMK3 health found; MK1 and MK2 not; the timer cheats patch the program |
| Training switches in spare input bits | yes, then taken | the spare bits carry the netplay version now; a 32-bit input would make room |
| Spectating through the server's relay | yes | GekkoNet's spectators would push 2.4 MB states over peer-to-peer |
| A 5-minute match catches up in 10 to 16 s | yes | measured: 1,200 to 1,800 frames per second, so 10 to 15 s |
| MK1 is YM2151 + DAC + OKI; DCS mixes in FBNeo | yes | four DCS channels is usual, not fixed; `$55AB` unconfirmed for the arcade boards |
| A shared library for the online client | yes | `MatchController` is where the copies differ |

## Known limits

- One match between two PCs so far (Next, 1).
- The server does not pair players by version (Next, 6).
- A drawn match (P17: nobody has won when the game goes to GAME OVER, as when both players stand still until every
  round runs out) is read from each game's own state byte (`kModeRam` in `GameSession.cpp`, the research in [END-SIGNS.md](END-SIGNS.md): a fight seen, then GAME
  OVER, the enter-a-code screen or the attract loop, and nobody on 2 wins, standing 30 frames) and reported as a draw
  (`outcome: draw`, both players' reports must agree). It was found by observation, not from the games' code, on the
  four sets, with draws made by two copies standing still and by writing the health bytes; no draw by a double KO or
  an equal-health timeout was made with button presses (player 1's hit always lands first). Both players need the
  version with it: with an older one on the other side the server gets one report and closes the match after 120 s.
  It reads a state that persists after the end of the match; START pressed within about a second of GAME OVER cuts the
  sign to the join screen, which counts as the same sign.
- MK1 counts win streaks, not totals, in the counters it was read from (0xA264 / 0xA2C0): after win-loss-win a player
  reads 1 again, so a match won 2-1 never showed 2 and was not reported (a 2-0 was). P17 reads the totals next to them
  (0xA266 / 0xA2C2) as the match's end once they stand 240 frames on 2, and for a drawn match's rounds; the 2-0
  matches the streaks read keep their timing. Checked by `tools/py/p17_probe.py` (win121, win212); an online MK1 match
  won 2-1 was not played between two copies (the games' own inputs make 2-0s).
- A late viewer waits about 10 to 15 s for each 5 minutes already played (the catch-up runs at 1,200 to 1,800 frames
  a second), and a viewer plays about 20 frames behind the players, so King of the Hill's rating can open just
  before the viewer sees the match end.
- A found match waits for the player (Settings, Accept matches automatically, off by default): its ACCEPT / DECLINE
  card comes up in the window in front, the game's too.
- FBNeo's license is non-commercial: no selling, no asking for donations, changes published. That is why the core is
  a separate DLL; the app's own code is MIT.
- The app is not code-signed, so Windows may warn before it first starts.
- The players bring the ROM sets: nothing from the games is in this repository or in the zips.
- A deploy restarts the server: who is connected drops for a few seconds (the apps sign back in by themselves) and
  open lobbies are lost. `tools/py/server_activity.py` shows who is on first.
