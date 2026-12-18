#pragma once
// Crash notes (HANDOFF P13), in both programs. A crash (an exception nothing caught: in the core, the app, Qt) writes
// crash.txt and crash.dmp to the data folder: the code, the module and offset it happened at, the thread, the game and
// what was being played, the version; and a minidump (MiniDumpNormal: the threads' stacks, no heap) that never leaves
// the PC, read with the release's PDBs (build\release-<version>). The launcher sends the note to the server once it is
// signed in (crash_report, docs/PROTOCOL.md 1.13: at once for a crash of the game's program, at the next start for its
// own) and then renames it crash-sent.txt, so each goes once. One of each is kept: a new crash writes over the last.
//
// The filter runs in a process that is falling over: it uses only Win32 calls on what install() prepared (the paths, a
// fixed buffer, dbghelp's MiniDumpWriteDump), no Qt, no allocation, no C runtime.
#include <QString>

namespace crashnote {

// first thing in main: program is "launcher" or "game". The data folder is MKA_DATA_DIR, else %APPDATA%\Ultimate Arcade
// Online, as Settings finds it; setDataDir gives Settings' own once it is known
void install(const char* program);
void setDataDir(const QString& dir);

// what the program is doing now, for the note: the game (its set: mk, mk2, mk3, umk3) and the mode (arcade, versus,
// training, preview, ranked, kasual, watch...; "menus" between games). GameSession::launch and stop fill it
void setDuring(const QString& set, const QString& mode);
// the calling thread runs a game (GameSession's): the note says "on the game thread"
void setGameThread();

// The hidden switch for tests: MKA_TEST_CRASH=<program> crashes that program's game thread at its 300th frame (a write
// to a null pointer, as a bad pointer in the core would); MKA_TEST_CRASH=<program>-main its main thread, 3 s after
// start. maybeCrashGame is called by the game thread every frame; armMainCrash once the program's event loop is up
void maybeCrashGame(quint64 frame);
void armMainCrash();

// the launcher: the note waiting to go (crash.txt), as crash_report sends it; false when there is none
struct Note {
    QString game, code, where, during;
};
bool waiting(Note* note = nullptr);
void markSent();  // crash.txt becomes crash-sent.txt

}  // namespace crashnote
