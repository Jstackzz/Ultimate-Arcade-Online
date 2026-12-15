# Toolchain and sources

## Tools (this PC, 2026-11-24)

| tool | where | for |
|---|---|---|
| VS 2026 Build Tools (MSVC 19.50), CMake, Ninja | `C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools`; `tools\vsenv.cmd` puts them on PATH | everything |
| Perl (Git for Windows' own) | `C:\Program Files\Git\usr\bin\perl.exe` | FBNeo's `gamelist.pl`, which writes the driver list |
| Qt 6.12.0 msvc2022_64 | the MK3D project's `external\qt` (the root `CMakeLists.txt` finds it), or this repo's `external\qt` | the app (Quick, QuickControls2, Network) |
| Python 3.13 | on PATH | `tools\py\coretest.py` |

## Sources in `external/` (git-ignored)

| folder | from | notes |
|---|---|---|
| `FBNeo` | `git clone --depth 1 https://github.com/finalburnneo/FBNeo` (commit 61359e1, 2026-11-23) | upstream FBNeo has no libretro port any more; its headless front end (`src/burner/headless`, made for OpenEmu) is what `core/` builds on |
| `SDL3` | copied from the MK3D project's `recomp\mka\out\deps-src\sdl3` (3.4.16): `include`, `src`, `cmake`, `build-scripts`, `CMakeLists.txt`, `LICENSE.txt` | built static |
| `GekkoNet` | copied from the MK3D project's `external\GekkoNet` (commit 0d491a4) | built static with its asio UDP adapter |

## The core build (`core/CMakeLists.txt`)

FBNeo builds with Meson or its makefiles; neither is set up here, so the core lists its sources itself: the burn
library, the 6821 PIA, CVSD board, DAC, HC55516, MSM6295, YM2151 and sample sound, the TMS34010, ADSP-2100, 6809 and
Z80 cores, the Midway group (`dcs2k`, `midtunit`, `midwunit`, `midwayic`, `narc_sound`, `williams_adpcm`,
`yawdim_sound`) and the drivers `d_yunit`, `d_tunit`, `d_wunit`, plus the headless front end and the burner files it
borrows from `burner/sdl`.

What differs from upstream, all in the build (external/FBNeo stays as cloned):

- `burner/sdl` and `burner/headless` carry a POSIX `tchar.h`; MSVC searches the folders of including files, so those
  sources compile from copies in the build folder (`shadow/`), and `core/src/mka_shim.h` (force-included) maps
  `strcasecmp` and gives `dprintf`.
- `intf/cd/cd_interface.cpp` lists no CD backend for the headless build (a zero-size array MSVC rejects): compiled from a
  copy where the `_XBOX` line also covers `BUILD_HEADLESS` (`mka_patched_copy`, which stops the build when the text it
  replaces is gone).
- Left out, with stubs in `core/src/mka_stubs.cpp`: CD images and `cdlist.cpp`, hard disk images (`burn_hdd.cpp`, `ide.cpp`:
  only Killer Instinct), artwork overlays (`burn_artwork.cpp` needs plutosvg).
- `burner/sdl/scrn.cpp` answers `is_netgame_or_recording()` with 1 instead of 0 (a patched copy). FBNeo seeds its
  random numbers (`BurnRandomInit`) and the clock it gives a game from the PC's time unless a netgame or recording
  is on. The MK3 and UMK3 security chip reads those numbers, and the seed is in every saved state, so two PCs that
  started in different seconds were out of step from the first frame. With the netgame answer the seed and the date
  (2018-06-01) are fixed.
- `burn/drv/midway/midtunit.cpp` saves two more values in `TUnitScan` (a patched copy): `DrvFakeSound`, the countdown
  MK1's sound state port answers from, and `sound_inreset`, the sound CPU's reset line. Without them a rollback in MK1
  restored the machine with the countdown of the frames it had run ahead, and the two PCs went out of step. MK1's and
  MK2's states grow by 5 bytes.
- `core/src/mka_core.cpp` adds `MKA_State*` (whole-machine states in memory: one `BurnAreaScan` pass), `MKA_SetPaths`
  and the driver and ROM tables. `core/mka_fbneo.def` lists the DLL's exports.
- The app's build copies the core beside `UltimateArcade.exe` as a target of its own (`core_beside_app`). A copy run
  only when the app was linked again left an old core there after a change to the core alone.

## Facts the code relies on

- All Midway sets: 400x256 at 54.71 Hz (Y-Unit 54.70), sound at 48 kHz. State: about 2.4 MB (T-Unit, Wolf Unit),
  0.7 MB (Y-Unit); saving takes 0.7 ms, loading 0.06 ms; frames run 1,000 to 1,700 per second.
- One loaded copy of `arcade_fbneo.dll` runs one game: loading a second set into the same copy crashed, so a new game
  unloads the DLL and loads it again. The library reads ROM tables from a private copy (`cache\mka_tables.dll`).
- FBNeo's buttons for these drivers: fire 1 high punch, 2 block, 3 high kick, 4 low punch, 5 low kick, 6 run on the
  Wolf Unit (MK3, UMK3). On the T-Unit (MK1, MK2) fire 6 is a second block button ("Block 2"), on the Y-Unit an unused
  "Button 6": a press there was a block that ended at once, so the app sends RUN as BLOCK for the games without run
  (`FoldRun`, GameSession.cpp).
- Online, bits 12-15 of each player's input carry the netplay version (`kNetSync`; 0.1.x sent 0 there, and the core
  only reads bits 0-11): a desync against another version says so.
- A set without its battery RAM stops at "CMOS INVALID ... ANY BUTTON TO CONTINUE"; the app presses BLOCK now and then
  over the first 27 seconds of every boot (online, by frame number on both PCs).
- Online, both games run their power-on by themselves before netplay's frame 0: MK2 desynced when a rollback
  reached into its first frames, whose one-time set-up its saved state does not hold. A match (and Direct Connect)
  runs on through both players joining (`JoinPilot`: BLOCK past the CMOS screen, coins, player 1 starts, player 2 joins
  on its select screen, 2,392 frames, about a second undrawn at some 2,000 frames per second), so netplay starts on
  the select screen. `--net-test` keeps the 300 frames it was checked with (`join=1` runs the match's join instead).
  `RunPreroll` is that start and `NetFrame` a netplay frame: whatever replays a match from its inputs runs the same two.
- The versus stage (`kStageRam`, GameSession.cpp): each game's next stage is a RAM word, MK1 0xA304, MK2 0xC358, MK3
  0xC442, UMK3 0xC44C, beside its battle number, MK1 0xA344, MK2 0xC368, MK3 0xC452, UMK3 0xC45C (0 before a game, 1
  once one is on; it also reads 1 in an attract-mode fight). The word steps through a list after every match, and
  UMK3 keeps its own list. Online, the stage from the seed is written on the join's first frame with battle 1
  (frame 1736; UMK3 1709) and again after the join. MK1 sets the word itself on that same frame, so the write goes
  after it. Local Versus writes for 60 frames from the first START, whenever the word differs.
- Direct Connect's seed (`SwapSeed`): before booting, both games send `UAOSEED1`, their side, whether they have the
  other's number, and a random u32 over the game port every 100 ms. Each stops once it has the other's number and
  knows the other has its own. The packet fails GekkoNet's decoding, so a late one is dropped. It is plain Winsock with
  `SIO_UDP_CONNRESET` off: Qt's socket closed itself on the "port unreachable" Windows reports while the other game
  is not up yet. The same side on both ends, or a 0.1.x game's GekkoNet packets for 3 s, end it with a message.
- Round wins in RAM (FBNeo's "All RAM"): UMK3 0xC462 / 0xC464, MK3 0xC458 / 0xC45A, MK2 0xC36E / 0xC370, each 0, 1, 2
  through a match; MK1 0xA264 / 0xA2C0, in each player's own block, where a player who lost a round without a win of
  their own reads 255 and both go back to 0 about 3 seconds after the match.
- The server's `match_result` status is `agreed` for a counted match and `practice` for an Online Practice one.
- Local play: START plays two coins, then start (UMK3 wants 2 credits to start); the boot's BLOCK presses stop at a
  player's first START (after frame 300), else on the select screen they picked the fighter under the cursor (MK1's
  is Kano) and confirmed UMK3's mode.
- Hidden fighters (`UnlockHidden`, GameSession.cpp): MK3's EJB menu SMOKE writes CMOS slot 10h, UMK3's ENABLE
  HIDDENS slots 1Fh-21h (Mileena, Ermac, Classic Sub-Zero), all 0EDB0h. A slot is 4 CMOS words of a byte each, high
  byte first, at word 800h + 4 * slot (byte address 0x280000 + 2 * word, after a write to 0x290000 opens it); words
  8B0h-8B1h are the one's complement of the sum of the bytes of words 800h-8AFh. The game reads them into RAM at
  power-up (UMK3: words C43Ch, C43Eh, C440h), so the app writes CMOS before the first frame, or after a first boot
  restored the factory settings (frame 300) and then resets the machine; online, at that frame on both PCs.
- The app's data: `%APPDATA%\Ultimate Arcade Online` (settings.ini with the remembered sign-in, nvram, art: the
  cards' pictures, saved from the attract modes; online.log; sessions\<game>-<time>\game.log, the newest 20 matches).
  Up to 0.1.2 it was `%APPDATA%\MK Arcade Online`: the first start of 0.2.0 copies settings.ini, nvram, art and
  support from it, and leaves it as it was. `MKA_DATA_DIR` puts it elsewhere (two copies on one PC).
