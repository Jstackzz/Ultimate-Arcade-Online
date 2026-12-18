# Ultimate Arcade Online

(Called MK Arcade Online up to 0.1.2.) The arcade Mortal Kombat games (Mortal Kombat, Mortal Kombat II, Mortal Kombat 3, Ultimate Mortal Kombat 3) in one
controller-driven app that feels like a game's own launcher: a console-style menu, the games playing in the same
window, and rollback netplay. The player brings their own ROM sets; nothing from the games is in this repository.

The menus follow the idea of *Mortal Kombat: Legacy Kollection*, simpler: a title screen, a carousel of the four games
whose selected card plays that game's own attract mode (and blurs it across the whole screen), a row of modes, online
hub tiles, tabbed settings, an on-screen keyboard, a pause menu, all steered with a controller (or the keyboard).

## Status (2026-12-18)

| piece | state |
|---|---|
| Emulation core (`core/`, FBNeo's Midway drivers) | done: every MK1 to UMK3 set FBNeo has (Y-Unit, T-Unit, Wolf Unit), from the player's zips |
| Determinism | checked: drawn and undrawn frames, saving and loading every frame, replays from a saved state all give identical states (`tools/py/coretest.py`) |
| Rollback netplay (GekkoNet) | done and checked on all four games: two copies at 0 frames input delay re-ran 1,000 to 1,300 frames each (rollbacks 12 deep) and agreed at every confirmed checkpoint |
| App shell | done: Qt Quick menus, game thread with sound (SDL3) and frame pacing, controllers (SDL3) and keyboard |
| Menus | title, home carousel, online hub, sign-in, matchmaking, lobbies, tournaments, players online, leaderboard, direct connect, settings, in-game pause (Training: its options) |
| Two programs | the launcher is a window; a game opens in a program of its own, `UltimateArcadeGame.exe` (full screen by default), with its own window, taskbar entry and title, so OBS can capture it alone and a game that crashes leaves the launcher running; Alt+Tab goes back to the launcher during a game. Controllers go to the program in front; an online match keeps them (0.3.0) |
| Training | the TRAINING tile, all four games: health refilled, the round clock held, a dummy that stands, crouches, jumps, blocks, is a second controller or plays back what you recorded; switch sides; back to the select screen (0.2.0) |
| Controls | Settings, CONTROLS: each player's buttons and keys, remapped; by default the triggers block and the bumpers run (0.2.0) |
| Updates | the app finds a newer release on GitHub and offers it; A downloads it and restarts into it (0.2.0) |
| Local play | Arcade (1P) and Versus (2P); START puts in the credits and joins |
| Run-ahead | Arcade, Versus and Training show the game 2 frames on (Settings, DISPLAY: Off, 1, 2 or 3), so a step, a crouch and the select screens answer on the next frame and an attack a frame later (the games' own lag is 2 and 3 frames); online play never runs ahead |
| Keep awake | while a game's window is open or the online client is busy (a search, a match, a match watched), the PC does not sleep and the screen does not go dark |
| Crash notes | a crash of either program writes `crash.txt` and `crash.dmp` in the data folder; the launcher sends the note (not the dump) to the server once signed in, and still says the game closed |
| F3 reports | F3 in the game's window or the launcher sends the server a picture of the window, the game's own frame, the settings and the end of the log (no IP addresses, no user folders) |
| First start | on a PC that never signed in, the first PRESS START asks for an account (make one, or sign in), as the MK3D launcher does; B is "later" |
| Online without a server | Direct Connect (host or join by address) |
| Ranked, Kasual, Lobbies, Online Practice, Leaderboard | done, on the MK3D server (the same accounts): checked end to end on a local copy of the server, two copies of the app playing by themselves (UMK3 and MK1 Kasual, an MK2 ranked set of 3, an MK3 lobby, a UMK3 practice room). The server change that adds the arcade games (`mk3d-rollback/server`) is live on the Oracle server since 2026-11-24 |
| Players online, invites | each game's room on the server: who is on and what they are doing, its chat, and lobby invites (0.2.0) |
| Accepting a match | a found match shows an ACCEPT / DECLINE screen over whatever is open (the game's window too, Training while searching), with a chime (Settings, ONLINE) and its countdown; A or a click accepts, B held for a second or the DECLINE click declines; Settings, ONLINE, Accept matches automatically (off by default) skips it. A button held when it appears does nothing until it is let go of |
| After a match | the series screen (score, REMATCH, LEAVE; a ranked set goes on by itself, LEAVE SET asks first) shows in the game's own window, then the result and Elo move |
| Lobby invites | a card over any screen, a game's window too (a match being played waits); A or a click accepts, B held declines |
| Private matches | a one-on-one lobby for a friend, joined by its code or an invite (or listed for anyone); the score goes on from match to match with REMATCH and LEAVE |
| Draws | a match nobody won (its deciding round drawn too) ends as a draw: it counts for nobody and both players pick again |
| Training while searching | a Ranked or Kasual search opens that game's Training; the match found takes over its window (0.2.1) |
| Mouse | the launcher's menus take the mouse: point and click, the wheel, right click for back, the prompt bar's hints (0.2.1) |
| Tournaments | 8 or 16 players, single or double elimination, public or private, the bracket live, its matches watched; checked with eight players on a local server (0.2.0) |
| Spectating, King of the Hill | watching a lobby's match as it is played (a late viewer catches up first; the viewer's game checked equal to the players' in all four games), and King of the Hill lobbies: the winner stays, the line watches (0.2.0) |
| WaveNet | left out: the two WaveNet prototypes (`umk3w`, `umk3wp`) are not in the core |
| Hidden fighters | unlocked: Smoke in MK3; Mileena, Ermac and Classic Sub-Zero in UMK3 (the games' own CMOS unlocks, online too) |

What is done in more detail, the releases and the plans: [docs/ROADMAP.md](docs/ROADMAP.md).

## Build

```
tools\build.cmd
```

builds the core and the app (`UltimateArcade.exe`, the launcher, and `UltimateArcadeGame.exe`, the program each game plays
in) into `build\Release` and puts the Qt runtime beside them in `build\Release\app`.
Then `powershell -File tools\package.ps1` makes the players' zip, `dist\Ultimate-Arcade-Online-<version>-windows.zip`: the
app, the core, the Qt and Visual C++ runtimes (nothing to install), an empty `roms` folder, a readme
(`tools\package\README.txt`) and the licenses. Players unzip it, add their ROM sets and double-click `UltimateArcade.exe`.
Needs the VS 2026 Build Tools, Git (for its Perl) and Qt 6.12 msvc2022_64 (the MK3D project's copy is found by
itself). Toolchain and sources: [docs/SETUP.md](docs/SETUP.md).

## Play

Start `UltimateArcade.exe`. The ROM folder defaults to the `UMKL` folder on the Desktop (or `roms` beside the app); change it
in Settings, LIBRARY. Needed: `mk.zip`, `mk2.zip`, `mk3.zip`, `umk3.zip` (MAME or FBNeo sets; the core finds ROMs by
CRC, whatever their names). The menus (the launcher) are a window, as the MK3D launcher is, and it opens where it was last time.
A game opens in a program of its own, `UltimateArcadeGame.exe`, which the launcher starts: its window is full screen on
the launcher's monitor, with its own taskbar entry, icon and title (so OBS's Window Capture or Game Capture can take the
game alone), and if it ever crashes the launcher stays and says so. Alt+Tab goes back to the launcher while the game
runs (to see who is online and so on), and its "back to the game" banner or choosing the game's mode again comes back.
The controllers work only in the program you are playing in: while a game is open the launcher ignores them, except
while the launcher is in front and the game is one you play alone (it is paused then); an online match keeps them even
when its window is not the active one. Mouse and keyboard go to the window in front.
How the two programs work together: [docs/GAME-PROCESS.md](docs/GAME-PROCESS.md). A game you play alone pauses when you leave its window; an online match keeps running.
Closing the game's window quits a local game to the menu, and in an online match opens the pause menu (LEAVE MATCH).
When a game is over its window closes and the launcher comes forward. Settings, DISPLAY changes the launcher (Menus)
and the games between full screen and a window, F11 or Alt+Enter switches the window you are in, and a game in a window
keeps its own place.

**Mouse**: in the launcher, pointing at a button, card or line chooses it and a click does what A does; the wheel moves
through lists and the games, a right click is B, and the hints at the bottom are buttons. A found match is accepted with
a click; declining it is the mouse held on its decline bar for a second. In a game the pointer hides, and the pause menu
takes clicks.

| | controller | keyboard |
|---|---|---|
| move | d-pad or left stick | arrows or WASD |
| high punch, low punch | X / □, A / ✕ | U, J |
| high kick, low kick | Y / △, B / ○ | O, L |
| block (held as long as the trigger is) | LT or RT | I or Space |
| run (MK3, UMK3; MK1 and MK2 have none, there these block too) | LB or RB | K |
| coin and start | START | Enter |
| pause | BACK / VIEW | Esc |

In the menus: d-pad to move, A to choose, B to go back, LB / RB to switch games or tabs, Y for settings.

Settings, CONTROLS sets each player's buttons: choose an action, press A, then the button or key for it (one already
in use trades places with it); RESET TO DEFAULTS brings back the table above. The menus keep their own buttons, so no
mapping locks you out of them.

**Training** (the TRAINING tile): you against a dummy, with health refilled and the round clock held. The pause menu
sets the dummy (STAND, CROUCH, JUMP, BLOCK, CROUCH BLOCK, CONTROLLER 2 for a second player to drive it, or PLAYBACK of
what you recorded with RECORD THE DUMMY), switches sides, and goes back to the fighter select. At the fighter select
you pick your fighter, then the dummy's with the same controller (a second controller can pick for the dummy itself);
the box over the side being picked says whose it is.

**Training while searching** (Settings, ONLINE, on by default): a Ranked or Kasual search opens that game's Training
while you wait, with the search at the bottom of the screen. A match found ends Training and starts in the same window
(with auto-accept off, A accepts it there). CANCEL SEARCH in the pause menu stops the search and keeps you training.

**Run-ahead** (Settings, DISPLAY, 2 frames by default): the games answer a press 2 frames late on the select screens
and when moving, and 3 frames late for an attack. In Arcade, Versus and Training the app runs each frame, then that many
more with the same buttons held, shows the last, and goes back: the picture is that many frames ahead, the game, its
sound and its rules are not. At 2 a step, a crouch and the fighter select answer on the next frame and an attack a
frame later; 3 answers an attack at once too, but the quicker ones lose their first frame. Off, 1, 2 and 3 cost about
1, 2, 3 and 4 ms of the game's 18.3 ms frame. Online matches never run ahead (rollback is their way):
[docs/GAME-PROCESS.md](docs/GAME-PROCESS.md) has the measurements.

While a game's window is open, or a search, a match or a match watched is on, the PC does not go to sleep and the
screen stays on; the menus alone (their previews included) let it sleep as usual.

**If something crashes**, the program that crashed writes `crash.txt` (what crashed, where, in which game and mode) and
`crash.dmp` (for the developers, with the release's PDBs) in the data folder. The launcher sends the note to the server
once signed in (a crash of the game's program at once, one of its own at the next start) and renames it
`crash-sent.txt`; the dump stays on the PC.

**F3** sends a report of what you see: in the game's window a picture of the window, the game's own frame and a note of
the game, mode, match and display settings; in the launcher a picture of the launcher. The end of the log goes with
it, without IP addresses or user folders. It needs the sign-in; a toast says it went ("Report sent, thank you.") or
why not.

**Updates**: at each start the app asks GitHub for a newer release and, if there is one, offers it in the menus (A to
update now, B for later). Updating downloads the zip, checks it, replaces the app's files and starts the new version;
the roms folder, the settings and the sign-in stay.

## Online

ONLINE on a game's menu opens its hub. Everything but Direct Connect is on the MK3D server (`129.80.13.245:7777`, its
certificate pinned by fingerprint in `Settings.h`), with the MK3D launcher's accounts: sign in there, or make an
account. The server keeps the two products apart (the hello's `product`): arcade players see only the arcade games,
counts, lobbies and records, and MK3D players only theirs.

A PC that never signed in (no remembered sign-in, no name saved) connects as the app starts, and its first PRESS
START of a run opens the account screen on CREATE ACCOUNT (the password typed twice), with I ALREADY HAVE AN ACCOUNT
to sign in instead; B (Later) goes on to the home screen. That is the MK3D launcher's way: its account window opens by
itself the first time it is connected. With the server out of reach, START goes straight on.

- **Ranked**: first to 3 match wins takes the set; Elo moves once per set; the leaderboard ranks by it.
  A found match shows ACCEPT and DECLINE (`app/qml/OpponentFound.qml`, in whichever window is open: the launcher's, or
  the game's, over Training) with a chime (`FoundSound`, Settings, ONLINE, "Match found sound") and waits for A (or a
  click on ACCEPT) for 20 s; Settings, ONLINE, Accept matches automatically (off by default) takes it at once. A
  button that was already down when the card came up does nothing until it is let go of (a press meant for the
  game does not answer it: `QuietStart.qml`). An unanswered match keeps the two players apart for 90 s. To decline,
  hold B (or the mouse on the card) for a second: the search goes on. While a search runs only B does anything (it
  cancels).
- **Kasual**: anyone, with rematches as long as both want them.
- **After a match** (`app/qml/AfterMatch.qml`): after a Kasual match the window shows the score and REMATCH or LEAVE
  with the seconds left; a ranked set shows who won and goes on to its next match by itself (LEAVE SET, with a
  question first, counts as a loss). It is drawn in the game's window while the game's program is up and in the
  launcher's match screen otherwise; when the series is over the result (and a ranked set's Elo and rank) shows, and
  the search goes on in Training. A match nobody won (a draw) says DRAW and changes no score.
- **Input delay** (Settings, ONLINE) is 0 frames unless you pick another. A match adds frames only for its ping (none
  under 50 ms, about one more per 33 ms of round trip) and plays the larger of the two players' values. Direct Connect
  plays the setting as it is.
- **Lobbies**: a room with a 5-letter code (and a password if wanted), chat; both players ready starts the match.
- **Private matches** (MAKE A PRIVATE MATCH in LOBBIES): a room for two with no watchers. A friend joins by its
  code or an invite (INVITE is the room's first button while it waits), and its matches go on as a Kasual series:
  the score, REMATCH and LEAVE after each. LEAVE takes the player out of the room and the other stays in it as host;
  "one-on-one match anyone can join" lists the room (tagged ONE ON ONE) instead of hiding it. The client says
  `duel` in its hello's `features`: a server older than the MK3D server's PROTOCOL 1.10.4 (2.0.23) does not know
  the word and refuses to make one. Whether the live server runs that version is for the owner's deploy to say.
- **Online Practice**: a private room for two, joined by its code; endless fights, no records. Leaving the match
  un-readies the player, so no new one starts until they are ready again.
- **Leaderboard**: each game's ranked board.
- **Tournaments**: 8 or 16 players, single or double elimination, public or private (a code and a password).
  Create one, join one, or QUICK JOIN; the bracket fills in as results come, your next match is highlighted, and
  READY starts it in the game window. WATCH plays one of its matches being played; READY while you watch ends the
  watch first.
- **Spectating**: A on a full or playing lobby watches its match in the game window, with a WATCHING banner. The
  viewer's game replays both players' inputs from the start (a late viewer catches up at high speed first) and checks
  itself against the players' state every 300 frames. Nothing pressed reaches the match; the pause menu stops
  watching. WATCH in a tournament watches one of its bracket matches.
- **King of the Hill**: a lobby where the winner stays and the next in line plays; the line watches each match and
  can rate the king's win.
- **Players online**: who is signed in to each game's room (name, rank, what they are doing) live, and that game's chat room (200 characters a line, a few lines a second at most); the app tells the server which game it is in (`app/qml/Presence.qml`). **Lobby invites**: the host of a lobby invites a free player from the room (INVITE); the player gets a card over any screen, a game's window too (`app/qml/InviteCard.qml` in the launcher, `InviteAsk.qml` in the game's window; accept, decline, or it runs out after 45 s; a match being played waits for the end, and a button already held answers nothing).

The online client is the MK3D launcher's (`app/src/online`: ServerClient, MatchController, UdpRendezvous for the UDP
punch, TunnelBridge and the relay for players behind strict NATs). MatchController drives a game process through the
protocol's `start` / `park` and status lines; here `GameProcess` answers them from `GameSession` in the same process.
A match: both games boot with no battery RAM and join both players by a fixed script (about 2,400 frames, a second
undrawn, the same on both PCs), then rollback netplay starts on the select screen, where each player picks with their
own controller. The result comes from the games' own round counters in RAM (`kRoundRam` in `GameSession.cpp`, found
with `tools/py/ramscan.py`): 2 wins for a side, standing for 30 frames, is the match. A match nobody won (all
rounds timed out, or its fifth round drawn) ends in the game's GAME OVER, which each game shows in a state byte
(`kModeRam`): after a fight, that byte at GAME OVER (or what follows it) for 30 frames, with nobody on 2 wins, is a
draw: `result winner=0 draw=1 p1_rounds=a p2_rounds=b`, reported as the outcome `draw`. Both players need this
version: the other's report must say draw too.

## Tests

```
python tools/py/coretest.py --roms <rom folder> --out <folder> umk3 mk2 mk3 mk mkla4
```

boots each set, saves pictures of its attract mode, prints its state size and speed and replays frames from a saved
state (they must come out identical).

```
UltimateArcade.exe --net-test set=umk3 side=1 port=7101 peer=127.0.0.1:7102 delay=0 frames=2400 log=a.txt
UltimateArcade.exe --net-test set=umk3 side=2 port=7102 peer=127.0.0.1:7101 delay=0 frames=2400 log=b.txt
```

play scripted inputs against each other with rollback; `a.txt` and `b.txt` must list the same state hashes. `join=1`
runs a match's power-on and join first, `seed=<number>` picks the versus stage from that seed as a server's match
does (`seed=swap`: the two swap one, as Direct Connect does), and `shots=<folder>` saves side 1's picture at each
checkpoint. Lag between the two:

```
python -I tools/py/lagproxy.py --side1 7400 --side2 7401 --p1 7402 --p2 7403 --delay 60 --jitter 10 --loss 1
UltimateArcade.exe --net-test set=mk2 side=1 port=7400 peer=127.0.0.1:7402 delay=2 frames=2400 log=a.txt
UltimateArcade.exe --net-test set=mk2 side=2 port=7401 peer=127.0.0.1:7403 delay=2 frames=2400 log=b.txt
```

(`--delay` is one way, so 60 is a 120 ms round trip; also `--dup`, `--reorder`, `--duration`.)
`UltimateArcade.exe --shot out.png --nav start,down,accept` presses menu buttons and saves the window as a picture (with
`QSG_RENDER_LOOP=basic` when the window may be behind others, or its transitions never finish). Other steps:
`wait:<ms>`, `key:<name>` (a key a player presses in a game; `key:f3` a report), `type:<text>` (typed into the on-screen keyboard) and
`snap:<name>` (a picture part-way, `out-<name>.png`). While a game is open the game's program saves its window too
(`out-game.png`), and the steps go to the window in front, as a player's presses would; `focus:launcher|game`,
`g`-prefixed mouse steps (`gclick:x,y`) for the game's window, and with `--vpad` a virtual controller in both programs
(`vpad:a`; `MKA_INPUT_LOG=1` prints what each program made of it).

`UltimateArcade.exe --latency-test set=umk3 presses=12` starts Arcade from the launcher as a player does and measures,
in the game's program, how long a controller press takes to reach the screen, stage by stage (the game's own lag
frames apart from the app's; `runahead=0-3` sets run-ahead for the run): docs/GAME-PROCESS.md.

`UltimateArcade.exe --runahead-test set=umk3 mode=arcade|versus|training frames=3000 ahead=0,1,2,3` plays local play
by a script, without a window or sound, once per run-ahead from the same start (`MKA_TEST_SEED=<n>` makes the random
stages the same too), and prints what a tick costs (the real frame, the save, the frames run ahead, the load, ticks
late) and how each run compares with the one without run-ahead: the same sound every frame, the same state every 300
frames, and, on ticks whose inputs stayed the same, the picture of the real game N frames on (`RESULT ok`). `paced=0`
runs as fast as it can. `--training-test ... runahead=<N>` plays Training with run-ahead: with `MKA_TEST_SEED` set its
log is the same at every N.

A whole online match on this PC, against a local copy of the server (fresh database and certificate):

```
python -I tools/py/local_server.py <mk3d-rollback> <work folder> 17777 17778     (prints READY 17777 <fingerprint>)
set MKA_DATA_DIR=<folder A> & UltimateArcade.exe --online-test name=testerA pass=testpass123 game=umk3 ranked=0 autoplay=attack server=127.0.0.1:17777 fp=<fingerprint> port=17101
set MKA_DATA_DIR=<folder B> & UltimateArcade.exe --online-test name=testerB pass=testpass123 game=umk3 ranked=0 autoplay=idle server=127.0.0.1:17777 fp=<fingerprint> port=17201
```

Each copy signs in (making its account the first time), searches, accepts (a test copy does so by itself, whatever
Settings say; `accept=0` leaves a found match unanswered) and plays: `attack` walks in and punches,
`idle` stands, so the attacker wins 2-0; both print `TEST OK` once the server agreed. `ranked=1 matches=3` plays a
ranked set; `lobby=host` and `lobby=join` a lobby match; `mode=sparring codefile=<file> leave_after=25` a practice
room (its code passed through the file) that the host leaves. `tools/py/server_activity.py` shows who is on a live
server (before a deploy restarts it).
`report_after=<seconds>` makes an F3 report that far into each match (`window=1` gives the game its window, so
the report has its picture), and `MKA_TEST_CRASH=game` crashes the game's program at its 300th frame shown
(`launcher`: the launcher's game thread, `launcher-main` and `game-main`: their main threads 3 s after start); the
crash note goes to the server. `local_server.py` writes the server's log to `server.log` in its work folder
(`CRASH` and `REPORT` lines) and keeps the reports in `reports`. `KeepAwake`'s switches are in `online.log`.

A whole tournament: `tour=host|join|quick` (with `size=8|16`, `double=1`, `start=<players>`, `codefile=<file>`,
`expect_place=<n>`) makes or joins one, says ready for each of its matches and passes once it is over, printing the
bracket and results it saw. `tools/py/arcade_tourbots.py <mk3d-rollback> --port 20000 --fp <fingerprint> --bots 4
--create --size 16 --players 8 --real tpa:attack,tpb:idle,tpc:idle,tpd:idle --spawn --exe <UltimateArcade.exe> --data <folder>`
runs one: four bots (stand-ins speaking the server's protocol; the first makes the tournament and shuffles the draw
until every match can be foreseen) and four real copies of the app, one of them attacking, and checks the bracket the
copies saw (the attacker wins its matches, a bot that meets a real player leaves, so the real one walks over).
With `--watch` the idle copies watch the matches being played whenever they have none of their own (`tourwatch=1`;
READY on their own match ends a watch), and at least one copy must have watched one to its end, every checkpoint equal
to the players'.

Spectating and King of the Hill, the same way: `lobby=watch codefile=<file> watch=1` joins the host's lobby to watch
one match (`watch_after=40`: only once it has run 40 s, a late viewer who catches up first), `hashlog=<file>` writes
the state's hash at every checkpoint of each match a copy plays or watches, and `lobby=host koth=1` makes a King of
the Hill lobby, whose joiners wait in line (`watch=<n>` matches watched, `rate=<0-10>` for each win they saw).
`tools/py/spectate_test.py` runs them: two players, a viewer from the start and a late one in each game (every
viewer's checkpoints must equal the players'), or a King of the Hill lobby of three.

```
python -I tools/py/spectate_test.py watch <UltimateArcade.exe> <mk3d-rollback> <work folder> 23000 mk mk2 mk3 umk3
python -I tools/py/spectate_test.py koth <UltimateArcade.exe> <mk3d-rollback> <work folder> 23000 umk3
```

## Layout

```
core/          arcade_fbneo.dll: FBNeo's emulation core with only the Midway TMS34010 drivers, its headless front end,
               and mka_core.cpp (whole-machine states in memory for rollback, the ROM tables)   [FB Neo license]
app/src/       what both programs run (ArcadeCommon): EmuCore (loads the DLL), GameSession (game thread, sound, pacing,
               GekkoNet netplay, the online match's join, result and status lines), GameView (the picture in QML),
               InputHub (controllers, keyboard), Library (ROM checks), Settings, GamePipe (the two programs' socket);
               UltimateArcade.exe's main.cpp, GameHost (starts and talks to the game's program), Updater
app/src/game   UltimateArcadeGame.exe: main.cpp, GameLink (the launcher's messages, the online state it mirrors),
               LinkHandle (a server match's game)
app/src/online the MK3D launcher's online client (copied, marked as such), stand-ins for that launcher's own files
               (AppPaths, WinUtil, GameData, Style, GameProcess), ArcadeFeed (what a lobby match's games write for
               its spectators) and OnlineHub, what the menus see
app/qml/       the menus (module MKArcade, Main.qml) and the game's window (module MKArcadeGame, GameMain.qml)
tools/         build.cmd, vsenv.cmd; py/coretest.py, ramscan.py (finds round counters), local_server.py,
               server_activity.py, spectate_test.py
external/      FBNeo, SDL3, GekkoNet (git-ignored, docs/SETUP.md)
```

## Licenses

The app's own code (`app/`, `tools/`) is MIT. `core/` builds FinalBurn Neo, whose license is non-commercial (no
selling, no asking for donations, changes published): `arcade_fbneo.dll` is a separate file the app loads, and
`core/src/*.cpp` are under that license too. GekkoNet is BSD-2-Clause, SDL3 zlib, Qt 6 LGPL-3.0.
