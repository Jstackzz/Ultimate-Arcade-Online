#include "GameSession.h"

#include "CrashNote.h"

#include "EmuCore.h"
#include "InputHub.h"
#include "LatencyProbe.h"
#include "Settings.h"
#include "Training.h"
#include "online/ArcadeFeed.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QHash>
#include <QList>
#include <QRandomGenerator>
#include <QSettings>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>

#include <SDL3/SDL.h>
#include <gekkonet.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mstcpip.h>
#include <windows.h>
#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)  // mstcpip.h has it only for some Windows versions
#endif
#include <timeapi.h>

#include <chrono>
#include <cstdio>
#include <vector>

using Clock = std::chrono::steady_clock;

// what a netplay session needs, given by playNet (or by --net-test), or by playLink for a server's match
struct NetConfig {
    int side = 1;              // 1 left (P1), 2 right (P2)
    int localPort = 7101;
    std::string peer;          // host:port
    int delay = 2;             // input delay, frames
    int testFrames = 0;        // --net-test: frames to play with scripted inputs, then stop
    QString testLog;           // --net-test: state hashes every 300 frames
    bool testJoin = false;     // --net-test join=1: the match's power-on and join first, as a match has
    QString testShots;         // --net-test shots=<folder>: the picture at each checkpoint, side 1 only (frame<N>.png)
    bool link = false;         // a server's match: status lines for its GameProcess
    QString mode;              // link: "kombat" or "sparring"
    QString match;             // link: its id
    QString sessionDir;        // link: game.log
    std::string autoplay;      // link, tests: the local player's script ("attack", "idle")
    bool seeded = false;       // both games have the same seed for this match (the server's; or swapped, below)
    uint32_t seed = 0;
    bool swapSeed = false;     // Direct Connect (or --net-test seed=swap): the two games swap one before they boot
    bool feed = false;         // link: a lobby match's: what its spectators need goes out (linkFeed)
    bool watch = false;        // link: a spectator's: the match plays from both players' feeds, no GekkoNet
    std::shared_ptr<feed::WatchFeed> watchFeed;  // watch: those feeds, filled on the main thread (watchFeed)
    QString hashLog;           // link, tests: the state's hash every 300 frames, appended to this file
};

// ---------------------------------------------------------------------------------------------------------- FrameBox

quint64 FrameBox::put(const uint8_t* src, int w, int h, int pitch)
{
    QMutexLocker lock(&m_);
    if (img_.width() != w || img_.height() != h)
        img_ = QImage(w, h, QImage::Format_RGB32);
    // FBNeo writes 0x00RRGGBB; QImage's RGB32 wants the top byte at 0xFF
    for (int y = 0; y < h; y++) {
        const uint32_t* s = reinterpret_cast<const uint32_t*>(src + size_t(y) * pitch);
        uint32_t* d = reinterpret_cast<uint32_t*>(img_.scanLine(y));
        for (int x = 0; x < w; x++)
            d[x] = s[x] | 0xFF000000u;
    }
    return ++serial_;
}

bool FrameBox::take(QImage& out, quint64& serial)
{
    QMutexLocker lock(&m_);
    if (serial_ == serial || img_.isNull())
        return false;
    out = img_.copy();
    serial = serial_;
    return true;
}

// --------------------------------------------------------------------------------------------------------- helpers

namespace {

// sleeps to a point in time on a high resolution waitable timer, then spins the last half millisecond
class Pacer {
public:
    Pacer() { timer_ = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS); }
    ~Pacer() { if (timer_) CloseHandle(timer_); }
    void until(Clock::time_point t)
    {
        for (;;) {
            const auto left = t - Clock::now();
            if (left <= Clock::duration::zero())
                return;
            if (left > std::chrono::microseconds(1500) && timer_) {
                LARGE_INTEGER due;
                due.QuadPart = -LONGLONG(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                             left - std::chrono::microseconds(500)).count() / 100);
                SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE);
                WaitForSingleObject(timer_, INFINITE);
            } else {
                YieldProcessor();
            }
        }
    }

private:
    HANDLE timer_ = nullptr;
};

// An arcade game wants coins. Pressing START plays two coins (UMK3 takes 2 credits to start, or to continue), then
// start, so a player never sees a credit screen; the result is ordinary input, so online both games get it the same.
// That START goes out half a second late, with the stick as it was when the player pressed START: on MK2's, MK3's and
// UMK3's select screen START with UP held is the games' random select, so an UP pressed meanwhile picked a fighter.
class CoinPilot {
public:
    uint16_t apply(uint16_t raw)
    {
        constexpr uint16_t kStick = pad::Up | pad::Down | pad::Left | pad::Right;
        const bool start = raw & pad::Start;
        began_ = start && !lastStart_ && t_ == 0;
        if (began_) {
            t_ = 1;
            stick_ = raw & kStick;
        }
        lastStart_ = start;
        raw &= ~pad::Start;
        if (t_ > 0) {
            if (t_ <= 4 || (t_ >= 9 && t_ <= 12))
                raw |= pad::Coin;
            else if (t_ >= 26 && t_ <= 30)
                raw = uint16_t((raw & ~kStick) | stick_ | pad::Start);
            if (++t_ > 30)
                t_ = 0;
        }
        return raw;
    }
    bool began() const { return began_; }  // the last apply's START began a coin and start

private:
    int t_ = 0;
    bool lastStart_ = false;
    bool began_ = false;
    uint16_t stick_ = 0;  // the stick when START was pressed
};

// MK1 and MK2 have no RUN: their boards' sixth button is a second BLOCK input, and a held one blocked for only a
// moment in MK2. There the RUN buttons (a controller's shoulders, K) give the real BLOCK instead.
bool HasRun(const QString& set)
{
    return set.startsWith(QLatin1String("mk3")) || set.startsWith(QLatin1String("umk3"));
}
uint16_t FoldRun(uint16_t raw, bool hasRun)
{
    if (!hasRun && (raw & pad::Run))
        raw = uint16_t((raw & ~pad::Run) | pad::Block);
    return raw;
}

// Online every input carries this app's netplay version in its top four bits, which no game reads (EmuCore takes
// bits 0-11; 0.1.x sends 0 there). Two copies whose games would play out differently (another join, other RAM
// writes) can tell, and say so rather than "out of step". Raise it whenever what both games do online changes.
constexpr uint16_t kNetSync = 1;
constexpr int kSyncShift = 12;
constexpr uint16_t kPadMask = (1u << kSyncShift) - 1;

QString OtherVersionText(int theirs)
{
    return theirs == 0 ? QStringLiteral("The other player has an older version of the app, so your games can't play "
                                        "each other. Both players need the newest version.")
                       : QStringLiteral("The other player has a different version of the app, so your games can't "
                                        "play each other. Both players need the newest version.");
}

// A set started without its battery RAM shows "CMOS INVALID ... ANY BUTTON TO CONTINUE". Both players' BLOCK for a
// few frames now and then over the first seconds takes it on; by frame number, so it is the same on both PCs.
uint16_t BootPilot(uint64_t frame, bool freshNvram)
{
    if (!freshNvram || frame < 120 || frame > 1500)
        return 0;
    return (frame % 150) < 4 ? pad::Block : 0;
}

// Online both games join both players before netplay starts, with the same inputs on both PCs: BLOCK past the CMOS
// screen, coins for both, player 1 starts, then player 2 joins on player 1's select screen (pressed three times, for a
// screen that takes a moment to listen). Netplay's first frame is that select screen, where each player picks with their
// own controller. The same steps as tools/py/ramscan.py's boot_and_select, up to the picks.
struct JoinPilot {
    static constexpr uint64_t kBoot = 1700;
    static constexpr uint64_t kLength = kBoot + 4 + 30 + 4 + 240 + 3 * (4 + 30 + 4 + 60) + 120;
    static void at(uint64_t f, uint16_t& p1, uint16_t& p2)
    {
        p1 = p2 = 0;
        if (f < kBoot) {
            p1 = p2 = (f >= 120 && f <= 1500 && f % 150 < 4) ? uint16_t(pad::Block) : uint16_t(0);
            return;
        }
        f -= kBoot;
        if (f < 4) { p1 = p2 = pad::Coin; return; }
        f -= 4;
        if (f < 30) return;
        f -= 30;
        if (f < 4) { p1 = pad::Start; return; }
        f -= 4;
        if (f < 240) return;
        f -= 240;
        for (int i = 0; i < 3; i++) {
            if (f < 4) { p2 = pad::Coin; return; }
            f -= 4;
            if (f < 30) return;
            f -= 30;
            if (f < 4) { p2 = pad::Start; return; }
            f -= 4;
            if (f < 60) return;
            f -= 60;
        }
    }
};

// Where each game counts the rounds each player has won (FBNeo's "All RAM", found by tools/py/ramscan.py; MK1's are in
// each player's own block, with --reset, as it clears them about 3 s after the match, and it sets the loser's to 255
// after a round lost without a win): an online match's result is read from them. A player with 2 wins has won.
// MK1's are win STREAKS, not totals (P17 found it): after win-loss-win a player reads 1 again, so a match won 2-1 never
// shows 2 there (and a drawn one's rounds are wrong). MK1 keeps the totals next to them, which rise at the KO (the
// streak 207 frames later, after the finisher's window): cum1 and cum2. They are only read as the match's end for a
// win the streaks missed (kCumFrames in a row), so the timing of every match the streaks read stays as it was.
struct RoundRam {
    const char* set;
    uint32_t p1, p2;
    uint32_t cum1, cum2;  // 0: the counters above are totals
};
const RoundRam kRoundRam[] = {
    {"umk3", 0xC462, 0xC464, 0, 0},
    {"mk3", 0xC458, 0xC45A, 0, 0},
    {"mk2", 0xC36E, 0xC370, 0, 0},
    {"mk", 0xA264, 0xA2C0, 0xA266, 0xA2C2},
};
// frames MK1's totals must stand on 2 wins before they are the result (the streaks, when they read it, are there at
// about 237 after the KO; the match's after screen at 287 to 480)
constexpr int kCumFrames = 240;

// The game's own state byte ("mode"), the end sign of a match nobody won (P17). Every game keeps one: 2 is a fight
// running, 5 a round over, 3 the screen after a won match, 11 GAME OVER, 19 the enter-a-code screen (UMK3 and MK3), 1 the
// attract loop, 4 the join screen and 20 a credit shown in the attract loop (UMK3), 13, 9 and 7 the select screens. A
// match that ends with nobody winning (every round timed out at full health, or its fifth round drawn) goes from the
// fight to 11, then 19, then 1; a won match goes to 5 and 3 and on to the winner's next fight, so those come only
// minutes later, long after the win was read. A player pressing START from 26 frames before to a few hundred frames
// after the game over cuts the sign short, to 4 (or 20): the same event, so those count as the sign. The addresses
// were found by observation on the four sets (draws made by two copies standing still, and by writing the health).
struct ModeRam {
    const char* set;
    uint32_t mode;
};
const ModeRam kModeRam[] = {
    {"umk3", 0xC12C},
    {"mk3", 0xC12C},
    {"mk2", 0xC03A},
    {"mk", 0xA232},
};
const ModeRam* ModeRamFor(const QString& set)
{
    for (const ModeRam& m : kModeRam)
        if (set == QLatin1String(m.set))
            return &m;
    return nullptr;
}
constexpr uint8_t kModeFight = 2;
bool DrawSign(uint8_t mode)
{
    return mode == 11 || mode == 19 || mode == 1 || mode == 4 || mode == 20;
}
// frames a fight must run (mode 2 in a row) before a sign counts: the attract loop and the join screens before it
// show the same values
constexpr int kFightFrames = 30;
const RoundRam* RoundRamFor(const QString& set)
{
    for (const RoundRam& r : kRoundRam)
        if (set == QLatin1String(r.set))
            return &r;
    return nullptr;
}

// FBNeo's "All RAM" offset X is the CPU's byte address 0x200000 + X (its words little-endian), in all four games
constexpr uint32_t kRamBase = 0x200000;

// The versus stage. Each game keeps the next fight's stage in one RAM word that steps through a fixed list after every
// match, and a fresh boot puts it at the same place: every online match (each boots fresh) had the same stage, MK2's
// The Dead Pool, and so did a local Versus right after the game started. The app writes a stage picked from a seed:
// online the one both games share, on the first frame the game has started (its battle number reads 1; MK3 shows the
// stage's name on the select screen from then on), and again when the join is done; locally a random one, held for
// a second from a START (the game sets the word itself as it starts). The game reads the word when the fight loads.
// Only the stages versus mode plays: values past them are glitches, and UMK3's 2 repeats Jade's Desert.
struct StageRam {
    const char* set;
    uint32_t stage, battle;  // "All RAM" offsets of the stage word and the battle number (0 before a game, 1 once on)
    int count;
    uint8_t values[15];
};
const StageRam kStageRam[] = {
    {"mk", 0xA304, 0xA344, 6, {0, 1, 2, 3, 4, 5}},                                     // Courtyard ... Goro's Lair
    {"mk2", 0xC358, 0xC368, 9, {0, 1, 2, 3, 4, 5, 6, 7, 8}},                           // The Dead Pool ... Kahn's Arena
    {"mk3", 0xC442, 0xC452, 11, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10}},                   // Subway ... Pit 3
    {"umk3", 0xC44C, 0xC45C, 14, {0, 1, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14}},     // Subway ... Jade's Desert
};
const StageRam* StageRamFor(const QString& set)
{
    for (const StageRam& s : kStageRam)
        if (set == QLatin1String(s.set))
            return &s;
    return nullptr;
}
uint16_t StageFor(const StageRam& s, uint32_t seed)
{
    uint32_t x = seed;  // its bits mixed first, so seeds that are close pick stages far apart
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return s.values[x % uint32_t(s.count)];
}

// Direct Connect has no server to give both games the same seed, so before either boots they swap a random number
// over the game's own UDP port (then GekkoNet's) and both take the two together. Each sends its number every 100 ms,
// saying whether it has the other's, until it has the other's and knows the other has its own: a word from the other
// game saying so, or any other packet from it (its GekkoNet, already running). A late packet of this reaches GekkoNet,
// which drops it: it does not decode as one of its messages. Plain Winsock: Qt's socket closes itself on the "port
// unreachable" Windows reports while the other game has not started yet.
struct Swapped {
    bool ok = false;  // otherwise stopped (its player left the wait), or the error says why
    uint32_t seed = 0;
    QString error;
};
Swapped SwapSeed(int localPort, const std::string& peer, int side, const std::atomic<bool>& stop)
{
    Swapped r;
    sockaddr_in to{};
    to.sin_family = AF_INET;
    const size_t colon = peer.rfind(':');
    const int port = colon == std::string::npos ? 0 : atoi(peer.c_str() + colon + 1);
    const std::string host = colon == std::string::npos ? peer : peer.substr(0, colon);
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        r.error = QStringLiteral("Windows' network is not ready");
        return r;
    }
    bool found = port > 0 && port < 65536 && inet_pton(AF_INET, host.c_str(), &to.sin_addr) == 1;
    if (!found && port > 0 && port < 65536) {
        addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_DGRAM;
        addrinfo* res = nullptr;
        if (getaddrinfo(host.c_str(), nullptr, &hints, &res) == 0 && res) {
            to.sin_addr = reinterpret_cast<sockaddr_in*>(res->ai_addr)->sin_addr;
            found = true;
        }
        if (res)
            freeaddrinfo(res);
    }
    if (!found) {
        WSACleanup();
        r.error = QStringLiteral("The other player's address isn't one: type it as IP:PORT");
        return r;
    }
    to.sin_port = htons(u_short(port));
    const SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    BOOL reportReset = FALSE;  // an ICMP "port unreachable" must not stop it receiving
    DWORD unused = 0;
    WSAIoctl(sock, SIO_UDP_CONNRESET, &reportReset, sizeof(reportReset), nullptr, 0, &unused, nullptr, nullptr);
    sockaddr_in me{};
    me.sin_family = AF_INET;
    me.sin_port = htons(u_short(localPort));
    // a match through the server talks to the launcher's tunnel on this PC only: bound to the loopback, so Windows
    // Firewall has nothing to ask about the game's program; Direct Connect's peer is another PC
    const bool local = (ntohl(to.sin_addr.s_addr) >> 24) == 127;
    me.sin_addr.s_addr = htonl(local ? INADDR_LOOPBACK : INADDR_ANY);
    if (sock == INVALID_SOCKET || bind(sock, reinterpret_cast<sockaddr*>(&me), sizeof(me)) != 0) {
        if (sock != INVALID_SOCKET)
            closesocket(sock);
        WSACleanup();
        r.error = QStringLiteral("Port %1 is in use: close what uses it, or pick another port").arg(localPort);
        return r;
    }
    const DWORD waitMs = 20;  // each receive waits this long at most
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&waitMs), sizeof(waitMs));

    static const char kMagic[8] = {'U', 'A', 'O', 'S', 'E', 'E', 'D', '1'};
    const uint32_t mine = QRandomGenerator::system()->generate();
    uint32_t theirs = 0;
    bool haveTheirs = false, theyHaveMine = false, heardSwap = false;
    auto send = [&] {
        char d[14];
        memcpy(d, kMagic, 8);
        d[8] = char(side);
        d[9] = char(haveTheirs ? 1 : 0);
        for (int i = 0; i < 4; i++)
            d[10 + i] = char((mine >> (8 * i)) & 0xFF);
        sendto(sock, d, int(sizeof(d)), 0, reinterpret_cast<const sockaddr*>(&to), sizeof(to));
    };
    QElapsedTimer sent, oldGame;  // oldGame: since the other game's first packet that isn't one of these
    while (!stop.load() && !(haveTheirs && theyHaveMine)) {
        if (!sent.isValid() || sent.elapsed() >= 100) {
            send();
            sent.restart();
        }
        // a game of 0.1.x swaps nothing: it waits in GekkoNet, sending its packets, as this one waits here
        if (!heardSwap && oldGame.isValid() && oldGame.elapsed() > 3000) {
            r.error = QStringLiteral("The other player's app is older: both need Ultimate Arcade Online 0.2.0 or newer");
            break;
        }
        char d[1500];
        sockaddr_in from{};
        int fromLen = sizeof(from);
        const int n = recvfrom(sock, d, int(sizeof(d)), 0, reinterpret_cast<sockaddr*>(&from), &fromLen);
        if (n <= 0)
            continue;  // nothing yet (or an error Windows reports for an earlier send)
        const bool fromPeer = from.sin_addr.s_addr == to.sin_addr.s_addr && from.sin_port == to.sin_port;
        if (n == 14 && memcmp(d, kMagic, 8) == 0) {
            heardSwap = true;
            if (uint8_t(d[8]) == side) {
                r.error = side == 1 ? QStringLiteral("Both players chose Host: one of you must Join")
                                    : QStringLiteral("Both players chose Join: one of you must Host");
                break;
            }
            theirs = 0;
            for (int i = 0; i < 4; i++)
                theirs |= uint32_t(uint8_t(d[10 + i])) << (8 * i);
            haveTheirs = true;
            theyHaveMine = theyHaveMine || d[9] != 0;
        } else if (fromPeer && haveTheirs) {
            theyHaveMine = true;  // the other game has moved on to GekkoNet: it had this one's number
        } else if (fromPeer && !oldGame.isValid()) {
            oldGame.start();
        }
    }
    if (haveTheirs && theyHaveMine && r.error.isEmpty()) {
        // a few more, so the other game hears this one has its number too, should its last word have been lost
        for (int i = 0; i < 3; i++) {
            send();
            Sleep(15);
        }
        const uint32_t p1 = side == 1 ? mine : theirs, p2 = side == 1 ? theirs : mine;
        r.ok = true;
        r.seed = (p1 * 0x9E3779B1u) ^ p2;
    }
    closesocket(sock);
    WSACleanup();
    return r;
}
// how long a player's 2 wins must stand before they are the result: far beyond what a rollback reaches back
constexpr int kResultFrames = 30;
// A spectator (MK3D's rules, its netplay.cpp WaitForFeed and FastForward): a frame runs once both players' inputs for
// it are here; once they ran out it waits for kWatchLead more, as the feed comes in bursts (every 0.1 s); more than
// kFastFrom frames behind (a late viewer) it runs unseen, unheard and unpaced until within kFastUntil
constexpr uint64_t kWatchLead = 20;
constexpr uint64_t kFastFrom = 180;
constexpr uint64_t kFastUntil = 30;
constexpr qint64 kWatchDryMs = 30000;  // no inputs for this long: the players' match is gone
constexpr qint64 kWatchMeetMs = 45000;  // nothing at all from the players' games by then: they write no feed
// after the result the match's end plays on in both games (the winner's finisher, their pose) until both park
constexpr auto kAfterResult = std::chrono::seconds(6);

// tests (GameSession::setAutoplay): what an online match's local player presses, by netplay frame. Both pick the
// fighter under their cursor; then "attack" walks at the other and punches (as tools/py/ramscan.py's fight does) and
// "idle" stands still, so the attacker wins.
uint16_t Autoplay(const std::string& how, int side, uint64_t f)
{
    if ((f >= 10 && f < 14) || (f >= 74 && f < 78))
        return pad::HighPunch;
    // "attack" from frame 140; "attack@<frame>" from that frame (a longer match: a spectator test's late viewer)
    uint64_t from = 140;
    if (how.rfind("attack@", 0) == 0)
        from = std::strtoull(how.c_str() + 7, nullptr, 10);
    else if (how != "attack")
        return 0;
    if (f < from)
        return 0;
    const int t = int(f % 60);
    if (t < 36)
        return side == 1 ? pad::Right : pad::Left;
    if ((t >= 36 && t < 39) || (t >= 44 && t < 47))
        return pad::HighPunch;
    if (t >= 52 && t < 55)
        return pad::LowPunch;
    return 0;
}

// MK3 and UMK3 keep their hidden fighters' unlocks in CMOS, where their own EJB menus put them: UMK3's ENABLE HIDDENS
// writes slots 1Fh, 20h and 21h (Mileena, Ermac, Classic Sub-Zero), MK3's SMOKE slot 10h, all with the value 0EDB0h.
// A slot is four CMOS words of a byte each, high byte first, at word 800h + 4 * slot; words 8B0h-8B1h hold the one's
// complement of the sum of the bytes of words 800h-8AFh, which the game checks at power-up. The game copies the
// unlocks to RAM at power-up, so a change made after it booted counts from its next boot (a reset).
enum class Unlock { Nothing, Done, NotYet };
Unlock UnlockHidden(const EmuCore& core, const QString& set)
{
    static const QHash<QString, QList<int>> kSlots = {{QStringLiteral("umk3"), {0x1F, 0x20, 0x21}},
                                                      {QStringLiteral("mk3"), {0x10}}};
    const auto hidden = kSlots.find(set);
    if (hidden == kSlots.end())
        return Unlock::Nothing;
    constexpr uint32_t kCmos = 0x01400000 / 8, kEnable = 0x01480000 / 8;  // byte addresses
    auto rd = [&](int w) { return int(core.cpuReadWord(kCmos + uint32_t(w) * 2) & 0xFF); };
    auto wr = [&](int w, int v) {
        core.cpuWriteWord(kEnable, 0);  // opens CMOS for one write, as the game does
        core.cpuWriteWord(kCmos + uint32_t(w) * 2, uint16_t(v));
    };
    auto sum = [&] {
        int s = 0;
        for (int w = 0x800; w < 0x8B0; w++)
            s += rd(w);
        return s;
    };
    if (((~sum()) & 0xFFFF) != (rd(0x8B0) << 8 | rd(0x8B1)))
        return Unlock::NotYet;  // not set up yet: a first boot restores the factory settings
    static const int kUnlocked[4] = {0x00, 0x00, 0xED, 0xB0};
    bool changed = false;
    for (int slot : *hidden)
        for (int i = 0; i < 4; i++) {
            const int w = 0x800 + slot * 4 + i;
            if (rd(w) != kUnlocked[i]) {
                wr(w, kUnlocked[i]);
                changed = true;
            }
        }
    if (!changed)
        return Unlock::Nothing;
    const int c = (~sum()) & 0xFFFF;
    wr(0x8B0, c >> 8);
    wr(0x8B1, c & 0xFF);
    return Unlock::Done;
}
// a first boot has restored its factory settings by then (MK3 and UMK3 at frame 116), and no game takes a START yet
constexpr uint64_t kUnlockFrame = 300;

// The start an online game runs before netplay's frame 0, the same on both PCs and for anyone who replays the match
// from its inputs (a spectator): the power-on, for a match the join of both players (JoinPilot) with the hidden
// fighters' unlock at kUnlockFrame, and with a seed the versus stage (StageRam), written on the frame the game has
// started (its battle number reads 1) and again once both players have joined. Netplay's frame f is then the board's
// frame preroll + f, where BootPilot goes on (NetFrame).
struct Preroll {
    uint64_t frames = 0;  // its length (BootPilot goes on from there)
    int stage = -1;       // the stage it wrote; -1 none
    bool done = false;    // false: stopped part-way
};
Preroll RunPreroll(EmuCore& core, const QString& set, bool join, std::optional<uint32_t> seed, bool unlockLater,
                   const std::function<void()>& unlockAfterBoot, const std::atomic<bool>& stop)
{
    Preroll r;
    r.frames = join ? JoinPilot::kLength : 300;
    const StageRam* s = join && seed ? StageRamFor(set) : nullptr;
    const uint16_t stage = s ? StageFor(*s, *seed) : 0;
    bool started = false;
    uint64_t f = 0;
    for (; f < r.frames && !stop.load(); f++) {
        uint16_t p1 = 0, p2 = 0;
        if (join)
            JoinPilot::at(f, p1, p2);
        else
            p1 = p2 = BootPilot(f, true);
        if (join && unlockLater && f == kUnlockFrame)
            unlockAfterBoot();  // the same frame on both PCs: they stay alike
        core.setPads(p1, p2);
        core.runFrame(false);
        if (s && !started && core.cpuReadWord(kRamBase + s->battle) == 1) {
            core.cpuWriteWord(kRamBase + s->stage, stage);
            started = true;
        }
    }
    r.done = f == r.frames;
    if (s && r.done) {
        core.cpuWriteWord(kRamBase + s->stage, stage);
        r.stage = stage;
    }
    return r;
}

// The fighter select's countdown, held in local play, so only a player picks (in Training the player picks the
// dummy's fighter too, with the same controller: Trainer::pads). Each game runs its select screen (also a continue's
// or a challenger's) from a "master" process that sleeps 3 frames a tick for 0x140 ticks (17.5 s; no timer is shown),
// then picks the fighter under each cursor still choosing. The ticks are the process's saved A11, at its block + 0x60
// (32 bits); the games write 0x140 there themselves when a random select starts. The process is the one whose saved
// A7 (block + 0xE0) is the countdown loop's return address. Process blocks are linked from a list head by their first
// 32 bits; all addresses are the TMS34010's bit addresses. For these ROM revisions: MK1 5.0, MK2 3.1, MK3 2.1, UMK3
// 1.2 (the sets' own; others find no such process, and their countdown runs as the arcade's did).
struct SelectClock {
    const char* set;
    uint32_t head;  // the active process list's head
    uint32_t wake;  // the countdown loop's return address after its 3-frame sleep
};
const SelectClock kSelectClock[] = {
    {"mk", 0x01053320, 0xFFDB5010},
    {"mk2", 0x01068E30, 0xFF8942B0},
    {"mk3", 0x01069B90, 0xFF9E9320},
    {"umk3", 0x0106A0A0, 0xFFA68710},
};
const SelectClock* SelectClockFor(const QString& set)
{
    for (const SelectClock& c : kSelectClock)
        if (set == QLatin1String(c.set))
            return &c;
    return nullptr;
}
void HoldSelectClock(const EmuCore& core, const SelectClock* c)
{
    if (!c)
        return;
    auto rd32 = [&](uint32_t bit) {
        return uint32_t(core.cpuReadWord(bit >> 3)) | uint32_t(core.cpuReadWord((bit >> 3) + 2)) << 16;
    };
    uint32_t p = rd32(c->head);
    for (int n = 0; p && n < 256; n++, p = rd32(p)) {
        if (rd32(p + 0xE0) != c->wake)
            continue;
        const uint32_t ticks = (p + 0x60) >> 3;
        core.cpuWriteWord(ticks, 0x0140);
        core.cpuWriteWord(ticks + 2, 0x0000);
        return;
    }
}

// one netplay frame, a player's or a spectator's: both players' inputs (without their netplay version bits) and the
// board's boot helper, which goes on from the preroll
void NetFrame(EmuCore& core, uint64_t preroll, uint64_t f, uint16_t p1, uint16_t p2, bool draw)
{
    const uint16_t boot = BootPilot(preroll + f, true);
    core.setPads(uint16_t((p1 & kPadMask) | boot), uint16_t((p2 & kPadMask) | boot));
    core.runFrame(draw);
}

// how colourful a picture is (Hasler and Suesstrunk), so a card shows a fighter rather than a black fade
double Colorfulness(const uint8_t* px, int w, int h, int pitch)
{
    double srg = 0, syb = 0, srg2 = 0, syb2 = 0, lum = 0;
    int n = 0;
    for (int y = 8; y < h - 8; y += 4) {
        const uint8_t* row = px + size_t(y) * pitch;
        for (int x = 0; x < w; x += 4) {
            const double b = row[x * 4 + 0], g = row[x * 4 + 1], r = row[x * 4 + 2];
            const double rg = r - g, yb = 0.5 * (r + g) - b;
            srg += rg;
            syb += yb;
            srg2 += rg * rg;
            syb2 += yb * yb;
            lum += 0.3 * r + 0.59 * g + 0.11 * b;
            n++;
        }
    }
    if (!n)
        return 0;
    const double mrg = srg / n, myb = syb / n;
    const double vrg = srg2 / n - mrg * mrg, vyb = syb2 / n - myb * myb;
    const double c = std::sqrt(std::max(0.0, vrg + vyb)) + 0.3 * std::sqrt(mrg * mrg + myb * myb);
    const double bright = lum / n / 255.0;
    return c * std::min(1.0, bright * 3.0);
}

uint32_t Fnv(const uint8_t* p, size_t n)
{
    uint64_t h = 1469598103934665603ull;
    size_t i = 0;
    for (; i + 8 <= n; i += 8) {
        uint64_t v;
        memcpy(&v, p + i, 8);
        h = (h ^ v) * 1099511628211ull;
    }
    for (; i < n; i++)
        h = (h ^ p[i]) * 1099511628211ull;
    return uint32_t(h ^ (h >> 32));
}

// --net-test: a busy pattern of moves for a side, repeatable from the frame number
uint16_t Scripted(int side, uint64_t frame)
{
    uint16_t b = 0;
    if (frame % 600 < 3)
        b |= pad::Start;
    const int phase = int((frame / (7 + side * 3)) % 6);
    static const uint16_t dirs[] = {pad::Left, pad::Right, pad::Up, pad::Down, pad::Right, pad::Left};
    b |= dirs[phase];
    if ((frame + side * 5) % 11 < 3)
        b |= uint16_t(pad::HighPunch << ((frame / 11 + side) % 6));
    return b;
}

struct Audio {
    SDL_AudioStream* stream = nullptr;
    int rate = 48000;
    float gain = -1;
    bool open(int r)
    {
        rate = r;
        SDL_AudioSpec spec{SDL_AUDIO_S16, 2, r};
        stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (!stream)
            return false;
        SDL_ResumeAudioStreamDevice(stream);
        return true;
    }
    void close()
    {
        if (stream)
            SDL_DestroyAudioStream(stream);
        stream = nullptr;
    }
    void setGain(float g)
    {
        if (stream && g != gain) {
            SDL_SetAudioStreamGain(stream, g);
            gain = g;
        }
    }
    void put(const int16_t* s, int frames)
    {
        if (stream && s && frames > 0)
            SDL_PutAudioStreamData(stream, s, frames * 4);
    }
    int queuedFrames() const { return stream ? SDL_GetAudioStreamQueued(stream) / 4 : 0; }
    void clear()
    {
        if (stream)
            SDL_ClearAudioStream(stream);
    }
};

double MsSince(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }

// Run-ahead (local play: Arcade, Versus, Training; Settings, DISPLAY). The games answer a press some frames after they
// read it (their own code: 2 frames on the select screens, 3 in a fight). Each tick runs the real frame with the
// controllers as they are now, undrawn: its sound is the sound played, and what local play does after a frame
// (Training's dummy and refills, the select screen's held countdown, Versus' held stage) acts on it. Then the machine
// is saved, `frames` more are run with the same controllers, the last one drawn and shown, and the real state is
// loaded back. The picture is `frames` frames ahead of the game, so a press shows that much sooner; where the
// controllers change within those frames the next tick shows the new course, as a rollback does. Never online: a
// match's rollback, spectating and the tests' netplay play every frame as they did. --runahead-test measures it.
class RunAhead {
public:
    // after the real frame and what is written after it: `frames` more with the core's controllers as they are, keep()
    // after each (what local play writes after a frame that the picture shows: Training's refills, the held stage;
    // its argument is the frame's place, 1 to frames), the last drawn when draw; shown() while its picture is in the
    // core's; then the real state back. False (nothing run) when the state could not be saved
    bool run(EmuCore& core, int frames, bool draw, const std::function<void(int)>& keep,
             const std::function<void()>& shown, LocalTest::Frame* times = nullptr)
    {
        if (frames <= 0)
            return false;
        auto t = Clock::now();
        if (!size_)
            size_ = core.stateSize();
        if (state_.size() < size_)
            state_.resize(size_);
        const uint32_t len = size_ ? core.saveState(state_.data(), size_) : 0;
        const uint32_t extra = len ? core.saveExtra(extra_, sizeof(extra_)) : 0;
        if (times)
            times->save = float(MsSince(t));
        if (!len)
            return false;
        t = Clock::now();
        for (int i = 1; i <= frames; i++) {
            core.runFrame(draw && i == frames);
            if (keep)
                keep(i);
        }
        if (times)
            times->ahead = float(MsSince(t));
        if (shown)
            shown();
        t = Clock::now();
        core.loadState(state_.data(), len);
        if (extra)
            core.loadExtra(extra_, extra);
        if (times)
            times->load = float(MsSince(t));
        return true;
    }

    void reset() { size_ = 0; }  // the core started again: its size is measured anew

private:
    std::vector<uint8_t> state_;
    uint32_t size_ = 0;
    uint8_t extra_[EmuCore::kExtraSize] = {};  // what the state leaves out (EmuCore::saveExtra)
};

QRandomGenerator& PlayRng()
{
    thread_local QRandomGenerator rng;
    return rng;
}
// a game thread's choices start here: from MKA_TEST_SEED when set (each game the same), else from the system's
void SeedPlayRandom()
{
    bool seeded = false;
    const quint32 seed = qEnvironmentVariableIntValue("MKA_TEST_SEED", &seeded);
    PlayRng().seed(seeded ? seed : QRandomGenerator::global()->generate());
}

}  // namespace

quint32 PlayRandom() { return PlayRng().generate(); }

// ----------------------------------------------------------------------------------------------------- GameSession

GameSession::GameSession(InputHub* input, QObject* parent) : QObject(parent), input_(input)
{
    if (!SDL_WasInit(SDL_INIT_AUDIO))
        SDL_InitSubSystem(SDL_INIT_AUDIO);
}

GameSession::~GameSession()
{
    link_ = 0;  // closing the app: nothing to tell
    stop();
}

void GameSession::post(std::function<void()> f) { QMetaObject::invokeMethod(this, std::move(f), Qt::QueuedConnection); }

void GameSession::fail(quint64 generation, const QString& why)
{
    post([this, generation, why] {
        if (generation != generation_.load())
            return;
        error_ = why;
        emit errorChanged();
        emit ended(why);
    });
}

void GameSession::play(const QString& set, const QString& mode) { launch(set, mode, nullptr); }

void GameSession::playLocalTest(const QString& set, const QString& mode, const LocalTest& test)
{
    localTest_ = std::make_shared<LocalTest>(test);
    launch(set, mode, nullptr);
}

void GameSession::playNet(const QString& set, int side, int localPort, const QString& peer, int delay)
{
    auto net = std::make_shared<NetConfig>();
    net->side = side == 2 ? 2 : 1;
    net->localPort = localPort;
    net->peer = peer.trimmed().toStdString();
    net->delay = qBound(0, delay, 8);
    net->swapSeed = true;  // the stage: no server gives both games a seed
    launch(set, QStringLiteral("net"), net);
}

void GameSession::playNetTest(const QString& set, int side, int localPort, const QString& peer, int delay,
                              int frames, const QString& log, bool join, const QString& seed, const QString& shots)
{
    auto net = std::make_shared<NetConfig>();
    net->side = side == 2 ? 2 : 1;
    net->localPort = localPort;
    net->peer = peer.trimmed().toStdString();
    net->delay = qBound(0, delay, 8);
    net->testFrames = qMax(1, frames);
    net->testLog = log;
    net->testJoin = join;
    net->testShots = shots;
    if (seed == QLatin1String("swap")) {
        net->swapSeed = true;
    } else if (!seed.isEmpty()) {
        net->seeded = true;
        net->seed = uint32_t(seed.toLongLong(nullptr, 0));
    }
    launch(set, QStringLiteral("net"), net);
}

quint64 GameSession::playLink(const LinkStart& s)
{
    auto net = std::make_shared<NetConfig>();
    net->side = s.side == 2 ? 2 : 1;
    net->localPort = s.localPort;
    net->peer = s.peer.trimmed().toStdString();
    net->delay = qBound(0, s.delay, 8);
    net->link = true;
    net->mode = s.mode;
    net->match = s.match;
    net->sessionDir = s.sessionDir;
    net->autoplay = autoplay_.toStdString();
    net->seeded = s.seeded;
    net->seed = s.seed;
    // a lobby match's spectators (Online Practice has none: the server lets nobody watch it)
    net->feed = s.feed && !s.watch && s.mode != QLatin1String("sparring");
    net->watch = s.watch;
    if (s.watch)
        net->watchFeed = std::make_shared<feed::WatchFeed>();
    net->hashLog = hashLog_;
    linkEnded_ = true;  // a match before this one (none should run) says nothing more
    launch(s.set, QStringLiteral("link"), net);
    link_ = generation_.load();
    linkMatch_ = s.match;
    linkMode_ = s.mode;
    linkResult_ = false;
    linkEnded_ = false;
    linkWatch_ = s.watch;
    watchFeed_ = net->watchFeed;
    park_ = false;
    const QString p1 = s.p1Name.isEmpty() ? QStringLiteral("PLAYER 1") : s.p1Name;
    const QString p2 = s.p2Name.isEmpty() ? QStringLiteral("PLAYER 2") : s.p2Name;
    linkNames_ = p1 + QStringLiteral("  VS  ") + p2;
    emit stateChanged();
    emit linkStarted(s.set);
    return link_;
}

void GameSession::watchFeed(quint64 link, const QByteArray& packets)
{
    if (link != 0 && link == link_ && watchFeed_)
        watchFeed_->add(packets);
}

void GameSession::parkLink(quint64 link)
{
    if (link == 0)
        return;
    if (link == link_ && running_ && worker_.joinable()) {
        park_ = true;  // the game thread stops once the match's end has played; onLinkDone says "ready"
        return;
    }
    // it stopped already (by itself, or its player left): back at the hold point now
    if (link == link_) {
        linkEnded_ = true;
        stop();
    }
    emit linkStatus(QStringLiteral("ready"), link);
    emit linkParked();
}

void GameSession::dropLink(quint64 link)
{
    if (link == 0 || link != link_)
        return;
    linkEnded_ = true;
    stop();
}

void GameSession::onLinkLine(quint64 generation, const QString& line)
{
    if (generation != link_)
        return;
    if (line.startsWith(QLatin1String("result")))
        linkResult_ = true;
    else if (line.startsWith(QLatin1String("desync")) || line.startsWith(QLatin1String("disconnected")) ||
             line.startsWith(QLatin1String("sparring_over")) || line.startsWith(QLatin1String("error")))
        linkEnded_ = true;
    emit linkStatus(line, generation);
}

void GameSession::onLinkDone(quint64 generation, bool byItself)
{
    if (generation != link_ || generation != generation_.load())
        return;
    if (worker_.joinable())
        worker_.join();
    running_ = false;
    if (park_.exchange(false)) {
        const quint64 link = link_;
        link_ = 0;
        watchFeed_.reset();
        set_.clear();
        mode_.clear();
        linkNames_.clear();
        emit stateChanged();
        emit linkStatus(QStringLiteral("ready"), link);
        emit linkParked();
        return;
    }
    // stopped by itself: its last status stands (a result, desync, disconnected) until the server's park
    if (byItself)
        linkEnded_ = true;
    emit stateChanged();
}

void GameSession::launch(const QString& set, const QString& mode, std::shared_ptr<NetConfig> net)
{
    stop();
    set_ = set;
    mode_ = mode;
    error_.clear();
    // for a crash's note: the game and what is played (a server's match by its kind)
    crashnote::setDuring(set, net && net->link ? (net->watch ? QStringLiteral("watch") : net->mode)
                              : mode == QLatin1String("net") ? QStringLiteral("direct connect")
                                                             : mode);
    netStatus_ = net ? (net->testFrames > 0 ? QStringLiteral("Connecting") : QStringLiteral("Loading the match"))
                     : QString();
    netPing_ = netRollback_ = 0;
    catchUp_ = -1;
    lastNet_ = net;
    paused_ = false;
    stop_ = false;
    running_ = true;
    const quint64 gen = ++generation_;
    emit errorChanged();
    emit stateChanged();
    emit netChanged();
    std::shared_ptr<LocalTest> localTest = std::move(localTest_);
    worker_ = std::thread([this, set, mode, net, gen, localTest] { run(set, mode, net, gen, localTest); });
}

void GameSession::stop()
{
    const quint64 link = link_;
    if (worker_.joinable()) {
        stop_ = true;
        worker_.join();
    }
    link_ = 0;
    watchFeed_.reset();
    if (running_ || !set_.isEmpty()) {
        crashnote::setDuring(set_, QStringLiteral("menus"));
        running_ = false;
        set_.clear();
        mode_.clear();
        linkNames_.clear();
        paused_ = false;
        emit stateChanged();
    }
    if (link) {
        // the player left the online match (its pause menu, or cancelled the wait): the protocol's game closed. After
        // its result, or once the server parked it (its end playing), that is only an early park; in Online Practice
        // its end
        const bool parked = park_.exchange(false);
        const bool quiet = linkEnded_;
        linkEnded_ = false;
        if (!quiet) {
            if (linkResult_ || parked)
                emit linkStatus(QStringLiteral("ready"), link);
            else if (linkMode_ == QLatin1String("sparring"))
                emit linkStatus(QStringLiteral("sparring_over match=") + linkMatch_, link);
            else
                emit linkStatus(QStringLiteral("error exited"), link);
        }
    }
}

void GameSession::setPaused(bool p)
{
    if (mode_ == QLatin1String("net") || mode_ == QLatin1String("link"))
        return;  // the other player's game would have to stop too
    if (paused_.exchange(p) != p)
        emit stateChanged();
}

void GameSession::restart()
{
    if (running_ && mode_ != QLatin1String("net") && mode_ != QLatin1String("link") &&
        mode_ != QLatin1String("training"))  // Training has its own: back to fighter select
        restart_ = true;
}

// --------------------------------------------------------------------------------------------- the game thread

void GameSession::run(QString set, QString mode, std::shared_ptr<NetConfig> net, quint64 generation,
                      std::shared_ptr<LocalTest> localTest)
{
    Settings* settings = Settings::instance();
    const bool preview = mode == QLatin1String("preview");
    const bool versus = mode == QLatin1String("versus");
    const bool training = mode == QLatin1String("training");
    const bool test = net && net->testFrames > 0;
    const bool link = net && net->link;
    const bool sparring = link && net->mode == QLatin1String("sparring");
    const bool watch = link && net->watch;  // a spectator's: both players' inputs come from their feeds
    const std::shared_ptr<feed::WatchFeed> wf = watch ? net->watchFeed : nullptr;
    const bool hasRun = HasRun(set);
    timeBeginPeriod(1);
    SeedPlayRandom();
    crashnote::setGameThread();

    // a server's match: what happens goes to its session's game.log, and its status lines to its GameProcess
    // tests (setHashLog): the state's hash every 300 frames, a line per checkpoint, played or watched
    FILE* hashLog = nullptr;
    if (link && !net->hashLog.isEmpty())
        hashLog = _wfopen(reinterpret_cast<const wchar_t*>(net->hashLog.utf16()), L"a");
    const QByteArray hashWho = !link ? QByteArray() : watch ? QByteArrayLiteral("watch")
                                                            : QByteArray("p") + QByteArray::number(net->side);
    auto logHash = [&](uint64_t f, uint32_t h, int stage) {
        if (!hashLog)
            return;
        fprintf(hashLog, "match %s %s frame %llu state %08x stage %d\n", net->match.toUtf8().constData(),
                hashWho.constData(), (unsigned long long)f, h, stage);
        fflush(hashLog);
    };
    FILE* gameLog = nullptr;
    if (link && !net->sessionDir.isEmpty())
        gameLog = _wfopen(reinterpret_cast<const wchar_t*>((net->sessionDir + QStringLiteral("/game.log")).utf16()), L"a");
    auto note = [&](const QString& line) {
        if (!gameLog)
            return;
        const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("hh:mm:ss.zzz "));
        fprintf(gameLog, "%s%s\n", stamp.toUtf8().constData(), line.toUtf8().constData());
        fflush(gameLog);
    };
    auto say = [&](const QString& line) {
        note(QStringLiteral("status: ") + line);
        if (link)
            post([this, generation, line] { onLinkLine(generation, line); });
    };
    bool linkByItself = false;  // link: the game stopped by itself rather than for a park or its player
    auto linkDone = [&] {
        if (gameLog)
            fclose(gameLog);
        gameLog = nullptr;
        if (hashLog)
            fclose(hashLog);
        hashLog = nullptr;
        if (link)
            post([this, generation, linkByItself] { onLinkDone(generation, linkByItself); });
    };
    if (watch)
        note(QStringLiteral("watching match %1: %2, from both players' feeds").arg(net->match, set));
    else if (link)
        note(QStringLiteral("match %1: %2, side %3, %4 from port %5, delay %6")
                 .arg(net->match, set).arg(net->side).arg(QString::fromStdString(net->peer)).arg(net->localPort)
                 .arg(net->delay));

    // the versus stage's seed, the same in both games (StageRam): the server's, or from a server too old to give one
    // the match's id, which both know; Direct Connect's two games swap one before they boot
    bool stageSeeded = net && net->seeded;
    uint32_t stageSeed = net ? net->seed : 0;
    if (link && !stageSeeded && !net->match.isEmpty()) {
        const QByteArray id = net->match.toUtf8();
        stageSeed = Fnv(reinterpret_cast<const uint8_t*>(id.constData()), size_t(id.size()));
        stageSeeded = true;
    }
    if (training) {  // a random stage, written as an online match's is
        stageSeeded = true;
        stageSeed = PlayRandom();
    }
    if (net && net->swapSeed) {
        post([this, generation] {
            if (generation != generation_.load())
                return;
            netStatus_ = QStringLiteral("Waiting for the other player");
            emit netChanged();
        });
        const Swapped swapped = SwapSeed(net->localPort, net->peer, net->side, stop_);
        if (!swapped.ok) {
            if (!swapped.error.isEmpty())
                fail(generation, swapped.error);  // otherwise stopped: its player left the wait
            linkDone();
            timeEndPeriod(1);
            return;
        }
        stageSeeded = true;
        stageSeed = swapped.seed;
    }

    // battery RAM: kept per set for local play; online both games start from none, so they boot alike (and each
    // --runahead-test run, so its runs can be compared)
    std::unique_ptr<QTemporaryDir> netNvram;
    QString nvramDir = settings->nvramDir();
    if (net || localTest) {
        netNvram = std::make_unique<QTemporaryDir>();
        nvramDir = netNvram->path();
    }
    EmuCore core;
    QString err;
    if (!core.load(settings->coreDll(), &err) ||
        !core.startGame(settings->romDir(), nvramDir, settings->supportDir(), set, &err)) {
        say(QStringLiteral("error ") + QString(err).replace(QLatin1Char('\n'), QLatin1Char(' ')));
        fail(generation, err);
        linkByItself = true;
        linkDone();
        timeEndPeriod(1);
        return;
    }

    // the hidden fighters (MK3, UMK3): unlocked in CMOS before the game first reads it, or, on a first boot (no
    // battery RAM yet, as every online match has), once it has restored its factory settings, and then it boots again
    bool unlockLater = UnlockHidden(core, set) == Unlock::NotYet;
    auto unlockAfterBoot = [&] {
        unlockLater = false;
        if (UnlockHidden(core, set) == Unlock::Done) {
            core.reset();
            note(QStringLiteral("hidden fighters unlocked in CMOS: the game boots again"));
        }
    };

    Audio audio;
    if (!test && !localTest)
        audio.open(core.sampleRate());
    const double fps = core.fps() > 1 ? core.fps() : 60.0;
    const auto period = std::chrono::duration<double>(1.0 / fps);
    const int samplesPerFrame = int(core.sampleRate() / fps);
    Pacer pacer;
    CoinPilot coins[2];
    // --latency-test (LatencyProbe.h): local play's frames are timed, and the frames after each press played again
    LatencyProbe* probe = !preview && !net && !localTest ? LatencyProbe::instance() : nullptr;
    if (probe)
        probe->setFrameRate(fps);

    // A watched match: both players' games say how they started (MEET) once their power-on and join are done, before
    // netplay's frame 0. This game starts as theirs did (the same power-on, join and the stage from their seed, below),
    // so its frame 0 is theirs, and their inputs play the match again.
    if (watch) {
        post([this, generation] {
            if (generation != generation_.load())
                return;
            netStatus_ = QStringLiteral("Waiting for the players");
            emit netChanged();
        });
        const QString key = QStringLiteral(" match=") + net->match;
        feed::WatchFeed::Meet meet[2];
        QString why;          // what stops the watch before it starts (said as an error)
        bool ended = false;   // the players' match ended before both games met
        QElapsedTimer waited;
        waited.start();
        while (!stop_.load() && !park_.load()) {
            if (wf->meet(0, meet[0]) && wf->meet(1, meet[1]))
                break;
            if (wf->over() < feed::kMaxFrames) {
                ended = true;
                break;
            }
            if (!wf->anything() && wf->otherFormat() > 0) {
                why = QStringLiteral("The players have another version of Ultimate Arcade Online: their match cannot "
                                     "be watched with this one.");
                break;
            }
            if (!wf->anything() && waited.elapsed() > kWatchMeetMs) {
                why = QStringLiteral("The players' games send nothing to watch (an older version of the app?).");
                break;
            }
            Sleep(5);
        }
        auto word = [&](int side, int w) {
            return w < int(meet[side].words.size()) ? int64_t(meet[side].words[size_t(w)]) : int64_t(-1);
        };
        if (!ended && why.isEmpty() && !stop_.load() && !park_.load()) {
            bool same = meet[0].seed == meet[1].seed && word(0, feed::kWordStage) == word(1, feed::kWordStage);
            for (int side = 0; side < 2; side++)
                same = same && word(side, feed::kWordFormat) == feed::kFormat &&
                       word(side, feed::kWordNetSync) == kNetSync &&
                       word(side, feed::kWordPreroll) == int64_t(JoinPilot::kLength);
            if (!same) {
                why = QStringLiteral("The players have another version of Ultimate Arcade Online: their match cannot "
                                     "be watched with this one.");
                note(QStringLiteral("the players' games met another way: netplay versions %1 and %2 (this one's %3), "
                                    "preroll %4 and %5, seeds %6 and %7")
                         .arg(word(0, feed::kWordNetSync)).arg(word(1, feed::kWordNetSync)).arg(kNetSync)
                         .arg(word(0, feed::kWordPreroll)).arg(word(1, feed::kWordPreroll))
                         .arg(meet[0].seed, 8, 16, QLatin1Char('0')).arg(meet[1].seed, 8, 16, QLatin1Char('0')));
            }
        }
        if (ended || !why.isEmpty()) {
            linkByItself = true;
            if (ended) {
                note(QStringLiteral("the players' match ended before their games met"));
                say(QStringLiteral("disconnected") + key);
                fail(generation, QStringLiteral("The match ended before it got going."));
            } else {
                note(why);
                say(QStringLiteral("error ") + why);
                fail(generation, why);
            }
            stop_ = true;  // nothing to play: the game closes
        } else if (!stop_.load() && !park_.load()) {
            stageSeeded = word(0, feed::kWordStage) != 0;
            stageSeed = meet[0].seed;
            note(QStringLiteral("the players' games met after %1 ms: seed %2, the stage %3, their input delays %4 "
                                "and %5")
                     .arg(waited.elapsed()).arg(stageSeed, 8, 16, QLatin1Char('0'))
                     .arg(stageSeeded ? QStringLiteral("from the seed") : QStringLiteral("the game's own"))
                     .arg(word(0, feed::kWordDelay)).arg(word(1, feed::kWordDelay)));
        } else {
            stop_ = true;  // parked (stopped watching) before the match came
        }
    }

    // --- the start, undrawn (RunPreroll)
    // Online, both games first run the same power-on by themselves: a driver's first frames do one-time set-up its
    // saved state does not hold (MK2's desynced when a rollback reached back into them), so netplay's frame 0 starts
    // after it. A match (not --net-test, which keeps the short one it was checked with, unless join=1) runs on to both
    // players joined: about 2400 frames, a second or so undrawn, and netplay starts on the select screen. Training
    // starts as a match does. Local play runs the power-on too, so the boot's BLOCK presses (past a CMOS screen) are
    // over before the player's first frame: on MK1's and MK2's select screen one after an early START picked the
    // fighter under the cursor. A first boot of MK3 or UMK3 unlocks the hidden fighters at its end and boots again.
    const StageRam* stageRam = StageRamFor(set);
    auto writeStage = [&](uint16_t v) { core.cpuWriteWord(kRamBase + stageRam->stage, v); };
    auto readWord = [&](uint32_t offset) { return core.cpuReadWord(kRamBase + offset); };
    const bool joinFirst = training || (net && (!test || net->testJoin));
    const auto prerollStart = Clock::now();
    const Preroll pre = RunPreroll(core, set, joinFirst, stageSeeded ? std::optional<uint32_t>(stageSeed) : std::nullopt,
                                   unlockLater, unlockAfterBoot, stop_);
    const uint64_t preroll = pre.frames;
    if (net) {
        note(QStringLiteral("power-on and join: %1 frames in %2 ms")
                 .arg(preroll)
                 .arg(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - prerollStart).count()));
        if (pre.stage >= 0)
            note(QStringLiteral("stage %1 (seed %2)").arg(pre.stage).arg(stageSeed, 8, 16, QLatin1Char('0')));
        post([this, generation, watch] {
            if (generation != generation_.load())
                return;
            netStatus_ = watch ? QStringLiteral("Watching") : QStringLiteral("Waiting for the other player");
            emit netChanged();
        });
    }
    const SelectClock* selectClock = preview ? nullptr : SelectClockFor(set);  // only a player picks (SelectClock)
    RunAhead runAhead;  // local play's (RunAhead)
    // Training (Training.h): the select screen the join ended on is kept for "back to fighter select", where the
    // next fight gets a new random stage; a --training-test plays its script here (its frames as the loop's below,
    // the countdown held) and the game stops
    std::unique_ptr<Trainer> trainer;
    if (training && !stop_.load()) {
        trainer = std::make_unique<Trainer>(core, set, [&] {
            if (stageRam)
                writeStage(StageFor(*stageRam, PlayRandom()));
        });
        trainer->joined();
        if (trainer->testing()) {
            // its frames run ahead as local play's do (undrawn: the script reads only the real game), so its log
            // shows that run-ahead leaves Training's real game as it is
            const int ahead = runAhead_.load();
            Trainer* t = trainer.get();
            if (trainer->runTest(stop_, [&, t, ahead] {
                    HoldSelectClock(core, selectClock);
                    runAhead.run(core, ahead, false, [t](int) { t->keepAhead(); }, nullptr);
                }))
                post([this, generation] {
                    if (generation == generation_.load())
                        emit ended(QStringLiteral("test finished"));
                });
            stop_ = true;
        }
    }
    GekkoSession* gekko = nullptr;
    int localHandle = 0, remoteHandle = 1;
    uint32_t stateSize = core.stateSize();
    FILE* testLog = nullptr;
    if (net && !watch) {
        gekko_create(&gekko, GekkoGameSession);
        GekkoConfig cfg{};
        cfg.num_players = 2;
        cfg.max_spectators = 0;
        cfg.max_input_prediction_window = 12;
        cfg.input_size = sizeof(uint16_t);
        cfg.state_size = stateSize;
        cfg.desync_detection = true;
        gekko_start(gekko, &cfg);
        gekko_net_adapter_set(gekko, gekko_default_adapter(uint16_t(net->localPort)));
        GekkoNetAddress addr{};
        addr.data = (void*)net->peer.c_str();
        addr.size = unsigned(net->peer.size());
        if (net->side == 1) {
            localHandle = gekko_add_actor(gekko, GekkoLocalPlayer, nullptr);
            remoteHandle = gekko_add_actor(gekko, GekkoRemotePlayer, &addr);
        } else {
            remoteHandle = gekko_add_actor(gekko, GekkoRemotePlayer, &addr);
            localHandle = gekko_add_actor(gekko, GekkoLocalPlayer, nullptr);
        }
        gekko_set_local_delay(gekko, localHandle, uint8_t(net->delay));
        gekko_set_disconnect_timeout(gekko, 6000);
        if (test && !net->testLog.isEmpty())
            testLog = _wfopen(reinterpret_cast<const wchar_t*>(net->testLog.utf16()), L"w");
        if (testLog && pre.stage >= 0)
            fprintf(testLog, "stage %d seed %08x\n", pre.stage, unsigned(stageSeed));
    }
    // A lobby match (net->feed): what its spectators need goes from the game thread to its GameProcess (linkFeed),
    // which passes it to the launcher's FeedLink: MEET now, before netplay's frame 0; then this player's own input of
    // every frame as netplay ran it, the state's checkpoints (CHECK) and, on the way out, END
    std::unique_ptr<feed::Writer> feedOut;
    uint64_t feedNext = 0;  // the next frame whose own input goes out
    auto sendFeed = [&](bool flush) {
        if (!feedOut)
            return;
        const QByteArray b = feedOut->take(flush);
        if (!b.isEmpty())
            post([this, generation, b] { emit linkFeed(b, generation); });
    };
    if (link && net->feed && !watch && pre.done && !stop_.load()) {
        feedOut = std::make_unique<feed::Writer>(net->side);
        const uint32_t words[feed::kMeetWords] = {feed::kFormat, kNetSync, uint32_t(preroll), stageSeeded ? 1u : 0u,
                                                  uint32_t(net->delay)};
        feedOut->meet(stageSeeded ? stageSeed : 0, words);
        sendFeed(true);
        note(QStringLiteral("spectator feed: on"));
    }

    quint64 shownSerial = 0;  // the last frame handed over (FrameBox's serial)
    quint64 shownCount = 0;
    auto present = [&]() {
        crashnote::maybeCrashGame(++shownCount);  // tests: MKA_TEST_CRASH (CrashNote.h)
        shownSerial = frames_.put(core.video(), core.width(), core.height(), core.pitch());
        if (!test)
            emit frameReady();
    };
    auto putAudio = [&]() {
        if (audio.stream) {
            const int vol = preview ? settings->volume() * settings->menuVolume() / 100 : settings->volume();
            audio.setGain(vol / 100.0f);
            audio.put(core.audio(), core.audioFrames());
            // keep about three frames queued: drop a burst that piled up (after a stall)
            if (audio.queuedFrames() > samplesPerFrame * 10)
                audio.clear();
        }
    };

    uint64_t frame = net ? 0 : preroll;  // local play goes on from its start; netplay counts its own frames from 0
    double bestArt = 0;
    QImage bestImg;
    auto next = Clock::now();
    bool wasPaused = false;

    // local Versus: a random stage, held for a second from the first START (StageRam); Arcade keeps the game's ladder
    const StageRam* localStage = versus ? stageRam : nullptr;
    uint16_t localStageValue = 0;
    uint64_t localStageUntil = 0;
    bool localStageHeld = false;
    int statsTick = 0, maxRollback = 0, rolledThisTick = 0, deepestRollback = 0;
    uint64_t rolledTotal = 0;
    std::map<uint64_t, std::pair<uint32_t, int>> pendingHash;  // a checkpoint: the hash, the stage word (-1: none)
    int remoteSync = kNetSync;  // the other game's netplay version, from the top bits of its inputs
    bool started = !net;
    QString lastStatus;
    // link: the match's result, read from the round wins on frames shown (a rollback runs a frame again before it is)
    const RoundRam* rounds = link && !sparring ? RoundRamFor(set) : nullptr;
    if (link && !sparring && !rounds)
        note(QStringLiteral("no round counters known for %1: this match reports no result").arg(set));
    int resultWinner = 0, resultFrames = 0;
    bool resultSaid = false, inMatchSaid = false;
    // P17: a match nobody won. fightFrames counts the frames of a fight running (the game's mode byte), fightSeen
    // latches once it ran kFightFrames in a row, drawFrames the frames the end sign has stood since
    const ModeRam* modes = link && !sparring ? ModeRamFor(set) : nullptr;
    int fightFrames = 0, drawFrames = 0, cumWinner = 0, cumFrames = 0;
    bool fightSeen = false;
    Clock::time_point resultAt;
    const QString matchKey = link ? QStringLiteral(" match=") + net->match : QString();
    // the result: a player's 2 wins standing kResultFrames frames, or (P17) a match nobody won: the game's end sign
    // (ModeRam: GAME OVER or what follows it) standing as long, after a fight was seen and with nobody on 2 wins. The
    // rounds each won are read as the result's are. A player reads it on the frames shown, a spectator on every frame
    // (all final); a rollback is at most a dozen frames deep, so a state that stands kResultFrames frames in a row
    // stands on both PCs, and the end sign does (it holds on, as a win's counters do), the same on both
    auto readResult = [&](uint64_t f) {
        if (!rounds || resultSaid)
            return;
        uint8_t ra = 0, rb = 0;
        core.readRam(rounds->p1, &ra, 1);
        core.readRam(rounds->p2, &rb, 1);
        const int a = ra <= 3 ? ra : 0, b = rb <= 3 ? rb : 0;
        const int w = a >= 2 && a > b ? 1 : b >= 2 && b > a ? 2 : 0;
        // the rounds each has won (MK1: its totals; the others' counters are totals)
        int ta = a, tb = b;
        if (rounds->cum1) {
            uint8_t ca = 0, cb = 0;
            core.readRam(rounds->cum1, &ca, 1);
            core.readRam(rounds->cum2, &cb, 1);
            ta = ca <= 3 ? ca : 0;
            tb = cb <= 3 ? cb : 0;
        }
        const int wt = ta >= 2 && ta > tb ? 1 : tb >= 2 && tb > ta ? 2 : 0;
        uint8_t mode = 0;
        if (modes)
            core.readRam(modes->mode, &mode, 1);
        if (mode == kModeFight) {
            if (++fightFrames >= kFightFrames)
                fightSeen = true;
        } else {
            fightFrames = 0;
        }
        // the end sign of a match nobody won: nobody has 2 wins by either count
        const bool drawSign = fightSeen && w == 0 && ta < 2 && tb < 2 && a < 2 && b < 2 && DrawSign(mode);
        if (w != 0 && w == resultWinner) {
            if (++resultFrames >= kResultFrames) {
                resultSaid = true;
                resultAt = Clock::now();
                note(QStringLiteral("result at frame %1").arg(f));
                say(QStringLiteral("result winner=%1 p1_rounds=%2 p2_rounds=%3").arg(w).arg(a).arg(b) + matchKey);
            }
        } else {
            resultWinner = w;
            resultFrames = w ? 1 : 0;
        }
        if (resultSaid)
            return;
        // MK1: a win the streaks never showed (2-1: win, loss, win) stands in the totals
        if (rounds->cum1 && w == 0 && wt != 0 && wt == cumWinner) {
            if (++cumFrames >= kCumFrames) {
                resultSaid = true;
                resultAt = Clock::now();
                note(QStringLiteral("result at frame %1 (from the totals)").arg(f));
                say(QStringLiteral("result winner=%1 p1_rounds=%2 p2_rounds=%3").arg(wt).arg(ta).arg(tb) + matchKey);
                return;
            }
        } else {
            cumWinner = rounds->cum1 && w == 0 ? wt : 0;
            cumFrames = cumWinner ? 1 : 0;
        }
        if (drawSign) {
            if (++drawFrames >= kResultFrames) {
                resultSaid = true;
                resultAt = Clock::now();
                note(QStringLiteral("draw at frame %1 (mode %2)").arg(f).arg(mode));
                say(QStringLiteral("result winner=0 draw=1 p1_rounds=%1 p2_rounds=%2").arg(ta).arg(tb) + matchKey);
            }
        } else {
            drawFrames = 0;
        }
    };
    // a watched match (MK3D's spectator: its netplay.cpp WaitForFeed and FastForward): whether its inputs ran out
    // (then it waits for kWatchLead more), whether it runs unseen to catch up, its own checkpoints waiting for the
    // players' CHECKs
    bool rebuffer = true, fast = false;
    QElapsedTimer dry, endWait, watchStats;
    Clock::time_point fastSince;
    uint64_t fastFrom = 0;
    std::map<uint64_t, uint32_t> myChecks;
    int checksMatched = 0, checksHalf = 0;
    if (watch && !stop_.load() && pre.done) {
        inMatchSaid = true;
        say(QStringLiteral("in_match") + matchKey);
    }

    while (!stop_.load()) {
        // the server's park: the match's end plays a few seconds after the result, then this game goes
        if (link && park_.load() && (!resultSaid || Clock::now() - resultAt >= kAfterResult)) {
            note(QStringLiteral("parked"));
            break;
        }
        if (restart_.exchange(false) && !net) {
            core.unload();
            if (!core.load(settings->coreDll(), &err) ||
                !core.startGame(settings->romDir(), nvramDir, settings->supportDir(), set, &err)) {
                fail(generation, err);
                break;
            }
            localStageHeld = false;
            runAhead.reset();
            unlockLater = UnlockHidden(core, set) == Unlock::NotYet;
            frame = RunPreroll(core, set, false, std::nullopt, unlockLater, unlockAfterBoot, stop_).frames;
            audio.clear();
            next = Clock::now();
        }
        if (paused_.load() && !net) {
            if (!wasPaused)
                audio.clear();
            wasPaused = true;
            Sleep(10);
            next = Clock::now();
            continue;
        }
        wasPaused = false;

        if (!net) {
            if (unlockLater && frame == kUnlockFrame)
                unlockAfterBoot();
            const auto tickStart = Clock::now();
            LocalTest::Frame rec;
            uint16_t p1 = 0, p2 = 0, raw1 = 0, raw2 = 0;
            if (localTest) {  // --runahead-test: the script, from the frame number
                raw1 = FoldRun(Scripted(1, frame - preroll), hasRun);
                raw2 = FoldRun(Scripted(2, frame - preroll), hasRun);
            } else if (input_ && !preview) {
                input_->refreshPads();  // the controllers as they are now, for the frame about to run
                raw1 = FoldRun(input_->padState(0), hasRun);
                raw2 = FoldRun(input_->padState(1), hasRun);
            }
            if (trainer) {
                trainer->pads(raw1, raw2, p1, p2);
            } else if (!preview) {
                p1 = coins[0].apply(raw1);
                p2 = versus ? coins[1].apply(raw2) : 0;
                if (localStage && !localStageHeld && (coins[0].began() || coins[1].began())) {
                    localStageHeld = true;
                    localStageValue = StageFor(*localStage, PlayRandom());
                    localStageUntil = frame + 60;
                }
            }
            // run-ahead (RunAhead): this many frames after the real one, whose picture is the one shown
            const int ahead = preview ? 0 : localTest ? localTest->ahead : runAhead_.load();
            core.setPads(p1, p2);
            if (probe)
                probe->beforeFrame(core, frame, p1, p2);
            auto t = Clock::now();
            core.runFrame(ahead == 0);
            rec.real = float(MsSince(t));
            if (trainer)
                trainer->afterFrame();
            HoldSelectClock(core, selectClock);
            if (localStageHeld && frame < localStageUntil && readWord(localStage->stage) != localStageValue)
                writeStage(localStageValue);  // the game sets the word as it starts: this one stands
            putAudio();  // the real frame's sound (the frames run ahead make their own, never played)
            if (localTest)
                rec.audio = Fnv(reinterpret_cast<const uint8_t*>(core.audio()), size_t(core.audioFrames()) * 4);
            const uint64_t real = frame;
            auto keepAhead = [&](int i) {  // after the frame `i` ahead of the real one: what the picture shows
                if (trainer)
                    trainer->keepAhead();
                if (localStageHeld && real + uint64_t(i) < localStageUntil &&
                    readWord(localStage->stage) != localStageValue)
                    writeStage(localStageValue);
            };
            auto show = [&] {
                present();
                if (localTest)
                    rec.shown = Fnv(core.video(), size_t(core.pitch()) * size_t(core.height()));
            };
            if (ahead == 0 || !runAhead.run(core, ahead, true, keepAhead, show, localTest ? &rec : nullptr))
                show();  // (a state that cannot be saved: the picture stays as it was for this frame)
            if (probe)
                // the same frames again without the press, as this tick plays them (Arcade: nothing kept ahead)
                probe->afterFrame(core, frame, shownSerial, [&](uint16_t a, uint16_t b) {
                    core.setPads(a, b);
                    core.runFrame(ahead == 0);
                    HoldSelectClock(core, selectClock);
                    if (ahead > 0)
                        runAhead.run(core, ahead, true, nullptr, nullptr);
                });
            if (preview && frame % 110 == 55) {
                const double s = Colorfulness(core.video(), core.width(), core.height(), core.pitch());
                if (s > bestArt) {
                    bestArt = s;
                    bestImg = QImage(core.width(), core.height(), QImage::Format_RGB32);
                    for (int y = 0; y < core.height(); y++)
                        memcpy(bestImg.scanLine(y), core.video() + size_t(y) * core.pitch(), size_t(core.width()) * 4);
                }
            }
            frame++;
            if (localTest) {
                LocalTest::Out& out = *localTest->out;
                rec.p1 = p1;
                rec.p2 = p2;
                rec.work = float(MsSince(tickStart));
                rec.late = Clock::now() - next > period;
                out.frames.push_back(rec);
                if ((frame - preroll) % 300 == 0) {
                    std::vector<uint8_t> st(stateSize);
                    const uint32_t len = core.saveState(st.data(), stateSize);
                    out.states.push_back({frame - preroll, Fnv(st.data(), len)});
                }
                if (frame - preroll >= uint64_t(localTest->frames)) {
                    out.stateBytes = stateSize;
                    out.fps = fps;
                    break;
                }
            }
        } else if (watch) {
            const uint64_t f = frame;  // the next frame to run, netplay's numbering
            const uint64_t have = wf->ready(), over = wf->over();
            if (!(have > f && (!rebuffer || have >= f + kWatchLead || have >= over))) {
                if (f >= over) {
                    // no frame from here on can come: the players' games stopped here. Online Practice ends so
                    if (sparring) {
                        note(QStringLiteral("the players' practice ended at frame %1").arg(f));
                        say(QStringLiteral("sparring_over") + matchKey);
                        linkByItself = true;
                        break;
                    }
                    if (!resultSaid) {
                        note(QStringLiteral("the players' match ended at frame %1, before its result").arg(f));
                        say(QStringLiteral("disconnected") + matchKey);
                        fail(generation, QStringLiteral("The match ended early: a player left it."));
                        linkByItself = true;
                        break;
                    }
                    // its end has played as far as the players' games went: the park (endWatch) ends it
                    if (park_.load()) {
                        note(QStringLiteral("parked at the end of the players' feed"));
                        break;
                    }
                    if (!endWait.isValid())
                        endWait.start();
                    if (endWait.elapsed() > 20000) {
                        linkByItself = true;
                        break;
                    }
                    Sleep(5);
                    continue;
                }
                if (!dry.isValid())
                    dry.start();
                rebuffer = true;
                if (dry.elapsed() > kWatchDryMs) {
                    note(QStringLiteral("no inputs from the players for %1 s at frame %2").arg(kWatchDryMs / 1000).arg(f));
                    if (!resultSaid) {
                        say(QStringLiteral("disconnected") + matchKey);
                        fail(generation, QStringLiteral("The players' inputs stopped coming."));
                    }
                    linkByItself = true;
                    break;
                }
                Sleep(1);
                next = Clock::now();
                continue;
            }
            dry.invalidate();
            rebuffer = false;
            // far behind the players (a viewer who came late): every frame runs unseen, unheard and unpaced until it
            // is close to them again, so the match comes on where the players are; the screen says how far it got
            const uint64_t behind = have - f;
            if (!fast && behind > kFastFrom) {
                fast = true;
                fastSince = Clock::now();
                fastFrom = f;
                audio.clear();
                note(QStringLiteral("%1 frames behind the players: catching up unseen").arg(behind));
            } else if (fast && behind < kFastUntil) {
                fast = false;
                const qint64 ms =
                    std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - fastSince).count();
                note(QStringLiteral("caught up with the players in %1 ms: frames %2 to %3, %4 behind them")
                         .arg(ms).arg(fastFrom).arg(f).arg(behind));
                say(QStringLiteral("caught_up frames=%1 ms=%2").arg(f - fastFrom).arg(ms) + matchKey);
                next = Clock::now();
                watchStats.invalidate();  // the screen says so at once
            }
            uint16_t p1 = 0, p2 = 0;
            wf->inputs(f, 1, &p1, &p2);
            NetFrame(core, preroll, f, p1, p2, !fast);
            if (f % feed::kCheckEvery == 0) {
                std::vector<uint8_t> s(stateSize);
                const uint32_t len = core.saveState(s.data(), stateSize);
                const uint32_t h = Fnv(s.data(), len);
                myChecks[f] = h;
                logHash(f, h, stageRam ? int(readWord(stageRam->stage)) : -1);
            }
            // its checkpoints against both players' own (CHECK): one that differs is out of step
            bool desynced = false;
            uint64_t desyncAt = 0;
            for (auto it = myChecks.begin(); it != myChecks.end() && !desynced;) {
                int settled = 0, theirs = 0;
                for (int side = 0; side < 2; side++) {
                    uint32_t h = 0;
                    if (wf->check(side, it->first, h)) {
                        settled++;
                        theirs++;
                        if (h != it->second) {
                            desynced = true;
                            desyncAt = it->first;
                            note(QStringLiteral("out of step with player %1 at frame %2: %3 here, %4 there")
                                     .arg(side + 1).arg(it->first).arg(it->second, 8, 16, QLatin1Char('0'))
                                     .arg(h, 8, 16, QLatin1Char('0')));
                        }
                    } else {
                        const feed::WatchFeed::End e = wf->end(side);
                        if (e.have && e.frames <= it->first + feed::kCheckAfter)
                            settled++;  // that player's game stopped before it sent this one
                    }
                }
                if (desynced)
                    break;
                if (settled == 2) {
                    if (theirs == 2)
                        checksMatched++;
                    else if (theirs == 1)
                        checksHalf++;
                    it = myChecks.erase(it);
                } else {
                    ++it;
                }
            }
            if (desynced) {
                say(QStringLiteral("desync frame=%1").arg(desyncAt) + matchKey);
                fail(generation, QStringLiteral("The watched match went out of step with the players' games at frame "
                                                "%1.").arg(desyncAt));
                linkByItself = true;
                break;
            }
            readResult(f);
            if (!fast) {
                present();
                putAudio();
            }
            frame = f + 1;
            if (!watchStats.isValid() || watchStats.elapsed() >= (fast ? 100 : 500)) {
                watchStats.start();
                const int pct =
                    fast ? int(std::min<uint64_t>(99, (f + 1 - fastFrom) * 100 / std::max<uint64_t>(1, have - fastFrom)))
                         : -1;
                const QString status = fast ? QStringLiteral("Catching up") : QStringLiteral("Watching");
                post([this, generation, pct, status] {
                    if (generation != generation_.load())
                        return;
                    netStatus_ = status;
                    catchUp_ = pct;
                    emit netChanged();
                });
            }
            if (fast)
                continue;  // unpaced
            // the board's rate; a little faster while further behind than the feed's bursts explain, so a stall is
            // made up for and the match stays live
            next += std::chrono::duration_cast<Clock::duration>(period * (behind > 3 * kWatchLead ? 0.97 : 1.0));
            const auto now = Clock::now();
            if (now - next > std::chrono::milliseconds(150))
                next = now;
            pacer.until(next);
            continue;
        } else {
            gekko_network_poll(gekko);
            // nothing goes in before the match has started: GekkoNet drops those inputs, so a START pressed while
            // waiting for the other player played its coins into nothing and was lost
            uint16_t mine = 0;
            if (started) {
                if (input_ && !test && net->autoplay.empty())
                    input_->refreshPads();  // the controllers as they are now, for this frame's input
                mine = test                    ? Scripted(net->side, frame)
                       : !net->autoplay.empty() ? Autoplay(net->autoplay, net->side, frame)
                                                : FoldRun(input_->padState(0), hasRun);
                mine = coins[0].apply(mine);
            }
            mine = uint16_t((mine & kPadMask) | (kNetSync << kSyncShift));
            gekko_add_local_input(gekko, localHandle, &mine);

            int count = 0;
            GekkoSessionEvent** sev = gekko_session_events(gekko, &count);
            for (int i = 0; i < count; i++) {
                switch (sev[i]->type) {
                case GekkoPlayerSyncing:
                    lastStatus = QStringLiteral("Syncing with the other player");
                    break;
                case GekkoPlayerConnected:
                case GekkoSessionStarted:
                    lastStatus = QStringLiteral("Connected");
                    started = true;
                    if (link && !inMatchSaid) {
                        inMatchSaid = true;
                        say(QStringLiteral("in_match") + matchKey);
                    }
                    break;
                case GekkoPlayerDisconnected:
                    if (link) {
                        linkByItself = true;
                        if (resultSaid) {
                            note(QStringLiteral("the other game left after the result"));
                        } else {
                            // Online Practice ends when one leaves; a match ends without a result
                            say((sparring ? QStringLiteral("sparring_over") : QStringLiteral("disconnected")) + matchKey);
                            fail(generation, QStringLiteral("The other player left"));
                        }
                    } else {
                        fail(generation, QStringLiteral("The other player left"));
                    }
                    stop_ = true;
                    break;
                case GekkoDesyncDetected: {
                    const auto d = sev[i]->data.desynced;
                    // the other game's netplay version, from its inputs: another one explains it
                    const bool otherVersion = remoteSync != kNetSync;
                    if (testLog)
                        fprintf(testLog, "DESYNC frame %d local %08x remote %08x\n", d.frame, d.local_checksum,
                                d.remote_checksum);
                    if (link) {
                        linkByItself = true;
                        note(QStringLiteral("desync at frame %1: local %2, remote %3; netplay version %4, theirs %5")
                                 .arg(d.frame)
                                 .arg(d.local_checksum, 8, 16, QLatin1Char('0'))
                                 .arg(d.remote_checksum, 8, 16, QLatin1Char('0'))
                                 .arg(kNetSync)
                                 .arg(remoteSync));
                        if (!resultSaid)
                            say(QStringLiteral("desync frame=%1").arg(d.frame) + matchKey);
                    }
                    if (!link || !resultSaid)
                        fail(generation, otherVersion ? OtherVersionText(remoteSync)
                                                      : QStringLiteral("The two games went out of step at frame %1")
                                                            .arg(d.frame));
                    stop_ = true;
                    break;
                }
                default:
                    break;
                }
            }

            int n = 0;
            GekkoGameEvent** ev = gekko_update_session(gekko, &n);
            int rolled = 0;
            for (int i = 0; i < n && !stop_.load(); i++) {
                GekkoGameEvent* e = ev[i];
                switch (e->type) {
                case GekkoSaveEvent: {
                    const uint32_t len = core.saveState(e->data.save.state, stateSize);
                    *e->data.save.state_len = len;
                    *e->data.save.checksum = Fnv(e->data.save.state, len);
                    break;
                }
                case GekkoLoadEvent:
                    core.loadState(e->data.load.state, e->data.load.state_len);
                    break;
                case GekkoAdvanceEvent: {
                    const uint16_t* in = reinterpret_cast<const uint16_t*>(e->data.adv.inputs);
                    const uint64_t f = uint64_t(e->data.adv.frame);
                    remoteSync = (in[net->side == 1 ? 1 : 0] >> kSyncShift) & 0xF;
                    const bool real = !e->data.adv.rolling_back;
                    if (real && link && f == 120)
                        note(QStringLiteral("netplay version %1, the other game's %2").arg(kNetSync).arg(remoteSync));
                    NetFrame(core, preroll, f, in[0], in[1], real);
                    // the spectators' feed: this player's own input as the frame ran, from its first run (netplay
                    // never predicts it, so every run of the frame has the same)
                    if (feedOut && f == feedNext) {
                        feedOut->own(in[net->side - 1]);
                        feedNext++;
                    }
                    // a checkpoint's hash is kept from the frame's last run (a rollback runs it again with the
                    // other player's real input) and written once no rollback can reach it any more
                    if ((testLog || hashLog || feedOut) && f % feed::kCheckEvery == 0) {
                        std::vector<uint8_t> s(stateSize);
                        const uint32_t len = core.saveState(s.data(), stateSize);
                        pendingHash[f] = {Fnv(s.data(), len), stageRam ? int(readWord(stageRam->stage)) : -1};
                    }
                    if (real)
                        readResult(f);
                    if (real) {
                        present();
                        putAudio();
                        if (test && net->side == 1 && !net->testShots.isEmpty() && f % 300 == 0) {
                            QImage shot(core.width(), core.height(), QImage::Format_RGB32);
                            for (int y = 0; y < core.height(); y++)
                                memcpy(shot.scanLine(y), core.video() + size_t(y) * core.pitch(), size_t(core.width()) * 4);
                            shot.save(net->testShots + QStringLiteral("/frame%1.png").arg(f));
                        }
                        for (auto it = pendingHash.begin(); it != pendingHash.end();) {
                            if (f >= it->first + feed::kCheckAfter) {
                                if (testLog) {
                                    fprintf(testLog, "frame %llu state %08x stage %d\n", (unsigned long long)it->first,
                                            it->second.first, it->second.second);
                                    fflush(testLog);
                                }
                                logHash(it->first, it->second.first, it->second.second);
                                if (feedOut)
                                    feedOut->check(it->first, it->second.first);
                                it = pendingHash.erase(it);
                            } else {
                                ++it;
                            }
                        }
                        sendFeed(false);
                        frame = f + 1;
                    } else {
                        rolled++;
                    }
                    break;
                }
                default:
                    break;
                }
            }
            rolledThisTick = rolled;
            rolledTotal += rolled;
            maxRollback = std::max(maxRollback, rolled);
            deepestRollback = std::max(deepestRollback, rolled);
            if (test && frame >= uint64_t(net->testFrames))
                break;
            if (++statsTick >= 27) {
                statsTick = 0;
                GekkoNetworkStats st{};
                gekko_network_stats(gekko, remoteHandle, &st);
                const int ping = int(st.avg_ping + 0.5f);
                const int rb = maxRollback;
                const QString status = started ? QStringLiteral("Online") : lastStatus.isEmpty()
                                                     ? QStringLiteral("Waiting for the other player") : lastStatus;
                maxRollback = 0;
                post([this, generation, ping, rb, status] {
                    if (generation != generation_.load())
                        return;
                    netPing_ = ping;
                    netRollback_ = rb;
                    netStatus_ = status;
                    emit netChanged();
                });
            }
        }

        // pacing: the board's own rate, nudged by the sound queue (locally) or by how far ahead of the other
        // game this one runs (online)
        double scale = 1.0;
        if (net) {
            if (gekko_frames_ahead(gekko) > 0.5f)
                scale = 1.016;
        } else if (audio.stream) {
            const int q = audio.queuedFrames();
            if (q > samplesPerFrame * 4)
                scale = 1.004;
            else if (q < samplesPerFrame * 2)
                scale = 0.996;
        }
        next += std::chrono::duration_cast<Clock::duration>(period * scale);
        const auto now = Clock::now();
        if (now - next > std::chrono::milliseconds(150) || (localTest && !localTest->paced))
            next = now;  // fell behind (a stall): start counting again from now
        if (!localTest || localTest->paced)
            pacer.until(next);  // a test runs in real time too, as two PCs would
        (void)rolledThisTick;
    }
    if (test || localTest)
        post([this, generation] {
            if (generation == generation_.load())
                emit ended(QStringLiteral("test finished"));
        });
    // the spectators' feed ends with the game: after its result (a park), or not (the other gone, out of step, left)
    if (feedOut) {
        feedOut->end(resultSaid);
        sendFeed(true);
        note(QStringLiteral("spectator feed: %1 frames").arg(feedOut->frames()));
    }
    if (watch && frame > 0) {
        note(QStringLiteral("watched %1 frames: %2 checkpoints matched both players' games, %3 one player's")
                 .arg(frame).arg(checksMatched).arg(checksHalf));
        say(QStringLiteral("watched frames=%1 checks=%2 half=%3").arg(frame).arg(checksMatched).arg(checksHalf) +
            matchKey);
    }

    // the attract mode's most colourful moment becomes the game's card, when it beats the one kept so far
    if (preview && !bestImg.isNull()) {
        QSettings scores(settings->artDir() + "/scores.ini", QSettings::IniFormat);
        if (bestArt > scores.value(set, 0.0).toDouble() + 1.0) {
            if (bestImg.save(settings->artDir() + "/" + set + ".png")) {
                scores.setValue(set, bestArt);
                post([this, set] { emit artChanged(set); });
            }
        }
    }
    if (gekko) {
        gekko_destroy(&gekko);
        gekko_default_adapter_destroy();
    }
    if (testLog) {
        fprintf(testLog, "frames %llu, frames run again by rollbacks %llu, deepest rollback %d\n",
                (unsigned long long)frame, (unsigned long long)rolledTotal, deepestRollback);
        fclose(testLog);
    }
    audio.close();
    core.unload();
    linkDone();  // the game port is free again before its GameProcess hears of it
    timeEndPeriod(1);
}
