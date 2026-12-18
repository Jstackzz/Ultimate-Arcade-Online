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
- The updater tells it to quit before an update installs (both exes are replaced).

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

The games' own logic, speed and frame rate are unchanged: no run-ahead, `kNetSync` and determinism as before.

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
