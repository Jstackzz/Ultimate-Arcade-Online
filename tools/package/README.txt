Ultimate Arcade Online @VERSION@
================================

The arcade Mortal Kombat games (Mortal Kombat, Mortal Kombat II, Mortal Kombat 3, Ultimate Mortal Kombat 3) in one
app, played with a controller or the keyboard: Arcade, Versus, and online with rollback netcode (Ranked, Kasual,
Lobbies, Online Practice, the leaderboard, Direct Connect).


GETTING STARTED
---------------

1. Unzip this folder somewhere of its own (the Desktop, Documents, a games folder). Do not run it from inside the zip.
2. Put your own ROM sets in the "roms" folder:  mk.zip  mk2.zip  mk3.zip  umk3.zip
   (MAME or FBNeo sets). The games are not included. Already have them somewhere else? Point the app at that folder
   in SETTINGS, LIBRARY.
3. Double-click UltimateArcade.exe.

Nothing else needs installing: everything the app needs is in this folder. Each game you start plays in a program of
its own, UltimateArcadeGame.exe, in its own window and taskbar entry (for streaming: OBS's Window Capture or Game
Capture can pick the game's window alone). The menus stay where they were; the controllers work only in the one you
are playing in.

The first time, Windows may say "Windows protected your PC". The app is not signed with a paid certificate, which is
all that message means: click "More info", then "Run anyway". (On Windows 11 with Smart App Control turned on, Windows
blocks apps that are not signed and gives no "Run anyway".)

The first time you play online, Windows Firewall asks about UltimateArcade: click "Allow", or online matches may not
connect. The first Direct Connect asks about UltimateArcadeGame the same way.


CONTROLS
--------

                      Controller                 Keyboard
  Move                d-pad or left stick        arrows or W A S D
  High punch          X / Square                 U
  Low punch           A / Cross                  J
  High kick           Y / Triangle               O
  Low kick            B / Circle                 L
  Block               LT or RT (hold)            I or Space
  Run (MK3, UMK3)     LB or RB                   K
                      (MK1 and MK2 have no run: there LB and RB block too)
  Coin and start      START                      Enter
  Pause               BACK / VIEW                Esc

In the menus: d-pad or arrows to move, A or Enter to choose, B or Esc to go back, LB / RB (Q / E) to change game or
tab, Y (Tab) for settings. The mouse works too: point and click, the wheel to scroll, a right click to go back, and the
hints at the bottom of the screen are buttons.

Settings, CONTROLS changes the buttons, for each player: choose an action, press A, then the button or key you want
for it (one already in use trades places). RESET TO DEFAULTS brings back the table above.

The menus (the launcher) open in a window, where it was last time. A game opens in its own window, full screen on the
launcher's monitor, and has its own taskbar entry: Alt+Tab goes back to the launcher while the game runs, to see who is
online and so on. A game you play alone (Arcade, Versus, Training) pauses when you leave its window; an online match
cannot, so it keeps running. Closing the game's window quits a game you play alone to the menu; in an online match
it opens the pause menu, where you can leave. When the game is over its window closes and the launcher comes forward.
Settings, DISPLAY changes the launcher (Menus) and the game (Games) between full screen and a window, and F11 or
Alt+Enter switches the window you are in. A game in a window remembers its own place.

Local play: ARCADE for one player, VERSUS for two controllers. START puts in the credits and joins.

RUN-AHEAD (Settings, DISPLAY; 2 frames unless you change it): the arcade games answer a button 2 or 3 frames late by
themselves (up to 55 ms). In Arcade, Versus and Training the app shows the game that many frames ahead, so a step, a
crouch or the fighter select answers on the next frame, and an attack one frame later. 3 frames answers attacks at
once too, but quicker moves then skip their first frame. Off turns it off. Online matches never run ahead.

SOMETHING LOOKS WRONG? Press F3 in the game (or in the menus): a picture of what you see, the game's own frame and the
app's log (without IP addresses or folder names) go to the server for the developers. You need to be signed in.

TRAINING: you against a dummy, with health refilled and the round clock held. The pause menu sets what the dummy
does (stand, crouch, jump, block, a second controller, or play back what you recorded), switches sides, and goes back
to the fighter select. At the fighter select you pick your fighter, then the dummy's.

While a Ranked or Kasual search runs, you wait in that game's Training; the match found starts in the same window.
CANCEL SEARCH in the pause menu stops the search and keeps you training (Settings, ONLINE turns this off).

UPDATES: when a newer version is out, the app offers it as it starts. A updates (it downloads, replaces its own files
and starts again; your roms folder, settings and sign-in stay), B is later.


ONLINE
------

The first time you press START, the app asks you to make an account on the MK3D Online server (a name and a
password), or to sign in with the one you have (MK3D Online accounts work here too: I ALREADY HAVE AN ACCOUNT). Not
now? Press B (Later): you can do it any time from a game's ONLINE.

The top right of the game menu says whether you are signed in: your name with a green dot when you are, NOT SIGNED IN
(click it to sign in) when you are not. With Remember me on, the app signs you in by itself each time it starts.

Pick a game, then ONLINE. Ranked, Kasual, Lobbies, Online Practice and the leaderboard need that account. Direct
Connect needs none: one player hosts, the other types the host's address (the host forwards the game port, 7101 UDP,
on their router).

  Ranked           first to 3 match wins takes the set; your Elo gives your rank.
  Kasual           anyone, with rematches.
  Lobbies          a room with a 5-letter code (and a password if you want one), with chat.
  Private match    in LOBBIES: a room for you and one friend, by its code or an invite. The score goes on from match
                   to match (REMATCH, LEAVE). Needs a friend with this version.
  Online Practice  a private room for you and a friend, joined by its code: fight as long as you like.
  Tournaments      8 or 16 players, single or double elimination, the bracket live. READY plays your match.
  King of the Hill a lobby where the winner stays on and the next in line plays; the line watches.
  Players online   who is on in each game, what they are doing, and the game's chat. A lobby's host can invite them.

A match that is found shows ACCEPT and DECLINE over whatever you are doing, a game's window too, with a chime
(Settings, ONLINE turns the chime off); A or a click accepts. To decline one, hold B for a second. Settings, ONLINE,
"Accept matches automatically" skips the question. A button you were already holding when it came up answers nothing
until you let go and press it again.

After a match, the game's window shows the score and REMATCH or LEAVE (a Ranked set goes on by itself; LEAVE SET asks
first, as leaving a set counts as a loss). A match nobody won is a draw: it counts for nobody and you both pick again.
A lobby invite arrives the same way, over the game you are in (not during a match: it waits for the end).

To watch a match, press A on a lobby that is full or playing (or WATCH in a tournament): it plays in the game window,
from the start, catching up first if it began a while ago. The pause menu stops watching.

Each player picks their fighter on the game's select screen with their own controller.

Settings, ONLINE has your region, the highest ping to search with, input delay, and "Hide my IP address from
opponents" (matches then go through the server).


WHERE THINGS ARE
----------------

Your settings, your sign-in and the games' saved settings: %APPDATA%\Ultimate Arcade Online
To start over, close the app and delete that folder.
If the app or a game crashes, it leaves crash.txt (what happened) and crash.dmp there. The note goes to the server the
next time you are signed in (then it is renamed crash-sent.txt); crash.dmp stays on your PC.


LICENSES
--------

See THIRD-PARTY.txt and the licenses folder. The emulation core (arcade_fbneo.dll) is FinalBurn Neo's, under its
non-commercial license: this app is free, and may not be sold.
