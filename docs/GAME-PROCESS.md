# The game's own program

Ultimate Arcade Online is two programs in one folder:

- `UltimateArcade.exe`, **the launcher**: the menus, the online client (ServerClient, MatchController, the UDP
  rendezvous and tunnel, OnlineHub), the screens' previews (attract mode), the updater. It owns `settings.ini`.
- `UltimateArcadeGame.exe`, **the game**: one game at a time, in a window of its own: the emulation core, the game
  thread with its sound and rollback (GameSession), the game's QML (GameMain.qml with GameScreen: the picture, the
  pause and training menus, the search banner, MATCH FOUND, rating a King of the Hill win), and an online match's game
  (LinkHandle) with its spectator feed.

Why: the game's window is an app of its own in Windows (its own taskbar entry, icon and title, such as "Ultimate Mortal
Kombat 3 - Ultimate Arcade Online"), so OBS's Window Capture and Game Capture can pick it alone; a crash of the game
leaves the launcher up; and each program keeps the controllers only while it is the one being played.

## Lifetimes

- The launcher starts the game's program when a mode is chosen (or a server match needs its game), with
  `--host <pipe name> --launcher-pid <pid>`, and puts it in a job object that kills it if the launcher dies. One game
  program at a time; it stays while its window is open or a server match holds a game in it, and is told to quit 1.5 s
  after it has neither (the next game starts a new one).
- The game's program quits when the launcher's socket closes. Started by hand (no `--host`), it starts the launcher
  instead, so a shortcut to the wrong exe still works.
- If it ends unexpectedly, the launcher drops its matches as a crashed game (MatchController's usual path, the server is
  told) and shows "The game closed unexpectedly ... The launcher is still here: choose it again".
  A crash leaves `crash.txt` and `crash.dmp` in the data folder (`CrashNote.h`, in both programs): the launcher sends
  the note to the server half a second later if signed in, and the match's own crash report stays quiet.
- The updater tells it to quit before an update installs (both exes are replaced).
- The launcher keeps the PC and its screen awake for both programs while the game's window is open or the online
  client is busy (`KeepAwake.h`): the request belongs to the thread that makes it, so only the launcher's main thread
  makes it. It lets go 2 s after the last reason went, so a game that follows another keeps it on.

## The socket

A named pipe (QLocalServer `UltimateArcade-<launcher pid>-<random>`, this user only), one JSON object per line,
`{"t": <type>, ...}` (GamePipe). What is sent before the other side is there waits. Nothing a player presses goes
through it: the game reads its own controllers and keys.

Launcher to game:

| t | fields | meaning |
|---|---|---|
| `play` | set, mode, launcher | a local game (arcade, versus, training); opens the window on the launcher's screen |
| `net` | set, side, port, peer, delay, launcher | Direct Connect |
| `open` | h, game, dir | a server match's game (GameProcess handle h; MK3D's game process, in this one) |
| `cmd` | h, line, [launcher] | MK3D's game commands: `start match=... `, `park`, `quit` |
| `drop` | h | that match's game goes |
| `front` | | bring the game's window forward (the launcher's banner, a mode chosen again) |
| `close` | | end the game and close its window (a lobby's match takes its place) |
| `stop` | | stop the game (tests: LEAVE MATCH) |
| `settings` | | `settings.ini` changed: read it again (volume, controls, display) |
| `online` | s | the online state the game's screens show (below), sent when it changes |
| `notice` | text | a notice for the search banner's toast |
| `quit` | | end the program |
| `test`, `shot` | step / file, frame | tests (--shot): a step for the game's window, a picture of it |
| `report` | | tests: an F3 report now (`--online-test report_after=`) |

Game to launcher:

| t | fields | meaning |
|---|---|---|
| `hello` | | connected |
| `window` | open, set, mode, active | the window's state (the launcher's GAME RUNNING banner, Presence, the controller rule) |
| `status` | h, line | MK3D's status lines for that match (`booting`, `ready`, `in_match`, `result ...`, `error ...`) |
| `gone` | h | that match's game ended |
| `linkStarted`, `linkParked` | set | a server match's game came up in the window / went |
| `set` | key, value | a setting the game changed (its window's place, the pause menu's volume...) |
| `call` | name, [arg] | the game's screens calling the online client: accept, decline, declineAndSearchOn, cancelSearch, standDown, stopWatching, leaveLobby, rate(n), rematch, leaveSeries(bool: the search it came from goes on), clearResult, answerInvite(bool: accept) |
| `report` | dir, set, mode, files | F3: the report's folder under `reports` (final.jpg, frame.png, info.txt); the launcher adds its logs and sends it (ReportSender) |
| `testDone`, `shot` | | tests |

The online state (`online.s`, OnlineMirror on the game's side, the `online` object its QML sees): phase, phaseText,
searchGame, searchRanked, searchSeconds, found (the MATCH FOUND card's map), acceptSeconds, autoAccepted, matchStage
(`found`, `accepted` ... for the ACCEPT screen), account (the player's name), invitation (the lobby invite's map:
from, game, lobby, code, duel) and inviteSeconds, series (the series' last `series` message: state, score, ranked,
lobby ...), seriesSeconds (what its `timeout` leaves), result (the last match's: you_won, score, drawn, status),
willSearchOn (the search that goes on after the series), lobby (id, rating), canRate, rateSeconds.
**A new field the game's screens need** goes in three places: GameHost::sendOnline,
OnlineMirror's properties (game/GameLink.h) and its state. A new call goes in GameHost's `kOnlineCalls` and
OnlineMirror's invokables.

### What the game's window shows of the online client

All of it is drawn by QML files both programs use (the `MKArcade` and `MKArcadeGame` modules list them), which read
`online`: in the launcher the real OnlineHub, in the game's window the mirror above.

- **The ACCEPT / DECLINE card** (`OpponentFound.qml`, `QuietStart.qml`): drawn over the game's screen (`GameScreen`
  `matchUp`) while `online.matchStage` is `found`, and over the launcher's screens (Main.qml draws found, then an
  invite, the keyboard, the quit question, the update: in that order). A button held when it came up is ignored
  until it is let go of (`InputHub.anyHeld`).
- **The after-match screen** (`AfterMatch.qml`, mode `after` of the window, GameMain.qml's second Loader): when the
  server's match ends and the series goes on (`series.state === "between"`) or the search goes on after it, the game
  program does not close with its match (`onLinkParked` -> `showAfter()`); REMATCH, LEAVE and the confirm of
  LEAVE SET call `rematch`, `leaveSeries(true|false)` and `clearResult`. A private match's series (`series.lobby` set)
  has no search after it: its LEAVE ends the series, takes the player out of the room and closes the window.
- **A lobby invite** (`InviteAsk.qml`): over the game's screen when `online.invitation` is set and no match is
  being played (`answerInvite(bool)`); the launcher's `InviteCard.qml` shows it when no game is open and, when the
  card in the game's window answered (the hub's `inviteAnswered`), closes the game and shows the room.
- **The sound of a found match** is the launcher's (`FoundSound`, SDL), once per found match.

## Settings

The launcher owns `settings.ini` (in the data folder). The game's program reads a copy (`game-settings.ini`, made at
its start and again on each `settings` message) and never writes the real one: what it changes (its window's place
and full screen, the pause menu's settings) goes to the launcher as `set`, which writes it, and keeps applying in the
game at once. Settings changed in the launcher reach the game with `settings`.

## Controllers, mouse and keyboard

Both programs open the controllers through SDL, each with `SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS`, so who listens
is decided by each program, not by the focus:

- the **launcher** ignores the controllers while a game is open, except while the launcher is the window in front and
  the game is a local one (which has paused, as it does when it loses the focus): then they drive the menus again;
- the **game** has them while its window is the one in front, and all through an online match (Direct Connect or a
  server match) whether its window is in front or not: an online match cannot pause.

"In front" is Windows' foreground window (`InputHub::inFrontOnly`, checked with `GetForegroundWindow` as the pads are
read), not only Qt's `active`: each program has an active window of its own, so both would count as active at once.

Mouse and keyboard follow the focus, as Windows gives them. A button held while the controllers change hands counts in
the program that takes them only once it is let go of and pressed again (the A that started a game, the one that ended
it). `MKA_INPUT_LOG=1` prints, per program, what it did with each press.

## Input delay

A press goes: controller -> SDL -> read by the game -> the emulated frame -> the frame handed to Qt's renderer ->
drawn and presented -> the display. The game program keeps that short:

- the controllers are read on the game thread right before each emulated frame (`InputHub::refreshPads`), not by a
  timer on the window's thread (0.2.1 polled on the GUI thread with a 2 ms timer that the menus' animations starved);
- the frame goes to the renderer as soon as it is made, and the window's swap chain holds one frame
  (`QT_D3D_MAX_FRAME_LATENCY=1`, unless set), so a drawn frame goes to the next refresh instead of queueing behind one;
- the game's window is the only window of its process: no menus, previews or animations share its GUI and render
  threads, and nothing of the launcher or the socket is on the input's way.

The games' own logic, speed and frame rate are unchanged, and online play (`kNetSync`, determinism) is as before.
What is left is the games' own lag, which run-ahead takes away in local play (below).

Measured with `--latency-test` (LatencyProbe.h: a virtual controller pressed by a script, each stage timed in the
game's program; "the app's part" is everything but the game's own lag frames), 12 presses per phase, windowed 1600x900,
on a PC whose display gave no vblanks during the runs (asleep: Qt's vblank thread off, the renderer at about 35 Hz,
and the last stage, present to the screen, not measurable; on an awake display the hand-off is shorter still):

| | 0.2.1 (one program) | the game's own program |
|---|---|---|
| UMK3 fight | 97.1 ms, the app's part 39.8 (press to read 22.4, to renderer 21.9) | 80.0 ms, the app's part 25.1 (read 9.7, renderer 13.0) |
| UMK3 select | 76.1 ms, the app's part 39.6 | 59.1 ms, the app's part 22.5 |
| MK1 fight | 95.9 ms, the app's part 41.1 | 81.9 ms, the app's part 23.4 |
| MK1 select | 76.2 ms, the app's part 50.6 | 50.4 ms, the app's part 18.7 |

The games' own lag is 3 frames in a fight and 2 on the select screens (18.28 ms a frame, 54.71 Hz) in both. Press to
read is now about half a frame on average, the least a game that reads its inputs once a frame can do.

### Run-ahead (local play)

The games answer a press some frames late by themselves: 2 frames for a step, a crouch and the select screens, 3 for an
attack. Arcade, Versus and Training run ahead of that (Settings, DISPLAY, Run-ahead: Off, 1, 2 or 3 frames; 2 by
default). Each tick of the game thread (`GameSession.cpp`, class `RunAhead`):

1. the real frame runs, undrawn, with the controllers just read; its sound goes to SDL (the only sound played);
2. the state is saved (the core's whole-machine state, 2.3 to 2.4 MB, and a few bytes rollback's state leaves out:
   MK1's DAC filter, `MKA_ExtraSave`, kept apart so netplay's states and checksums stay as they were);
3. N more frames run with the same controllers, the last one drawn and shown;
4. the state is loaded back.

So the picture is the game N frames on, as if the controllers stayed as they are, and the game itself, its sound and
everything Training and the tests read are the real frames'. Training's refills and the held stage are written into
the frames run ahead too, so they show; its dummy and the held select clock act on the real state only. Online
matches, Direct Connect, spectating and the test modes' netplay never run ahead.

Measured with `--latency-test set=<game> runahead=<N>` (12 presses per phase; the fight phase presses HIGH PUNCH, then
DOWN, then RIGHT), the game's own lag in frames and the median total, press to presented:

| | Off | 1 | 2 (default) | 3 |
|---|---|---|---|---|
| UMK3 select | 2 frames, 47.9 ms | 1, 33.4 ms | 0, 14.7 ms | 0, 17.7 ms |
| UMK3 punch | 3, 67.3 ms | 2, 52.0 ms | 1, 30.2 ms | 0, 18.5 ms |
| UMK3 crouch | 2, 54.8 ms | 1, 25.5 ms | 0, 7.2 ms | 0, 14.0 ms |
| UMK3 step | 2, 47.1 ms | 1, 30.3 ms | 0, 13.8 ms | 0, 17.5 ms |
| MK1 select | 2, 46.9 ms | 1, 25.5 ms | 0, 11.5 ms | 0, 17.8 ms |
| MK1 punch | 3 | 2 | 1 | (too few answered) |
| MK1 crouch | 2 | 1 | 0 | (too few answered) |

(In MK1's fight most of the probe's presses changed nothing on screen in time, with run-ahead off too; of those
answered, the lag is as shown.) At 3 a step, a crouch and the select screens are past their own lag: their first
frame is skipped. `--runahead-test` counts it: run with scripted inputs and compared frame by frame with run-ahead off,
the picture shown at a change of input differed from the real game's N frames on at 0 to 40 ticks in 3,000 at 2, and at
17 to 196 at 3; with the inputs steady, never. The sound, and the state every 300 frames, were the same as with
run-ahead off at every N, in all four games and all three modes.

What a tick costs (`--runahead-test`, paced, 3,000 frames, all four games at once, each in Arcade, Versus and Training;
a frame is 18.28 ms), and how often the picture shown was not the real game N frames on:

| run-ahead | a tick, p99 | of a frame | pictures off, input changed | input steady |
|---|---|---|---|---|
| Off | 1.3 to 1.9 ms | 7 to 10% | | |
| 1 | 2.6 to 3.7 ms | 14 to 20% | 0 to 1 of 750 to 1,378 | 0 |
| 2 | 3.8 to 5.2 ms | 21 to 28% | 0 to 40 of 1,408 to 2,418 | 0 |
| 3 | 3.9 to 6.8 ms | 21 to 37% | 17 to 196 of 1,973 to 2,997 | 0 |

A save and a load take about 0.1 ms each, a frame run ahead 0.8 to 1.0 ms. A few ticks ended late at every setting, Off
included (the thread woke late with four games running at once); the longest, 27 to 61 ms in Training at 2 and 3, came
at the same moment in all four processes, and Training alone at 2 had none late (its slowest tick 5.7 ms).

## Tests

The harnesses work across the two programs: `--shot` saves the game's window as `<picture>-game.png` (its program does
it) and sends the steps to the window in front; `--online-test` runs its games in the game's program without a window
(`--headless`); `--latency-test` starts Arcade from the launcher; `--vpad` gives both programs a virtual controller
(the controller rule). `--net-test` and `--training-test` run in either exe.

## For the game window's later work

Anything drawn over the game (cards, banners) belongs to the game's program: its QML module is `MKArcadeGame`
(app/CMakeLists.txt lists its files; a file both programs use is listed in both modules), its root GameMain.qml, the
game's screen GameScreen.qml. It sees `online` (OnlineMirror: only the fields above), `appSettings` (the settings
copy), `input`, `emu` (its GameSession), `training`, `library` and `gameLink`. What it needs from the launcher's
online client comes through the socket: add it to the online state, or a message of its own.
