#include "Training.h"

#include "EmuCore.h"
#include "GameSession.h"
#include "Settings.h"

#include <QDir>
#include <QImage>
#include <QMetaObject>
#include <QRandomGenerator>

#include <algorithm>
#include <cstring>

// ------------------------------------------------------------------------------------------------------ the options

static Training* g_training = nullptr;

Training::Training(Settings* settings, QObject* parent) : QObject(parent), settings_(settings)
{
    g_training = this;
    health_ = settings_->value(QStringLiteral("training/health"), true).toBool();
    timer_ = settings_->value(QStringLiteral("training/timer"), true).toBool();
    run_ = settings_->value(QStringLiteral("training/run"), true).toBool();
    const int d = settings_->value(QStringLiteral("training/dummy"), int(Stand)).toInt();
    dummy_ = d >= 0 && d < Playback ? d : int(Stand);  // a recording lasts as long as its game
    side_ = settings_->value(QStringLiteral("training/side"), 0).toInt() == 1 ? 1 : 0;
}

Training* Training::instance() { return g_training; }

void Training::keep(const char* key, const QVariant& v)
{
    settings_->setValue(QStringLiteral("training/") + QLatin1String(key), v);
}

QStringList Training::dummyNames() const
{
    return {QStringLiteral("STAND"), QStringLiteral("CROUCH"), QStringLiteral("JUMP"), QStringLiteral("BLOCK"),
            QStringLiteral("CROUCH BLOCK"), QStringLiteral("CONTROLLER 2"), QStringLiteral("PLAYBACK")};
}

void Training::setHealth(bool v)
{
    if (health_.exchange(v) == v)
        return;
    keep("health", v);
    emit changed();
}

void Training::setTimer(bool v)
{
    if (timer_.exchange(v) == v)
        return;
    keep("timer", v);
    emit changed();
}

void Training::setRun(bool v)
{
    if (run_.exchange(v) == v)
        return;
    keep("run", v);
    emit changed();
}

void Training::setDummy(int v)
{
    if (v < 0 || v >= DummyCount || (v == Playback && !recorded()))
        return;
    if (dummy_.exchange(v) == v)
        return;
    if (v != Playback)
        keep("dummy", v);
    emit changed();
}

void Training::stepDummy(int step)
{
    int v = dummy();
    do
        v = (v + (step < 0 ? DummyCount - 1 : 1)) % DummyCount;
    while (v == Playback && !recorded());
    setDummy(v);
}

void Training::setSide(int v)
{
    v = v == 1 ? 1 : 0;
    if (side_.exchange(v) == v)
        return;
    keep("side", v);
    emit changed();
}

void Training::gameSwitchedSides()
{
    side_ = 1 - side_.load();
    QMetaObject::invokeMethod(this, [this] {
        keep("side", side());
        emit changed();
    }, Qt::QueuedConnection);
}

void Training::gameRecorded(bool any)
{
    recorded_ = any;
    if (any)
        dummy_ = Playback;
    else if (dummy_.load() == Playback)
        dummy_ = Stand;
    QMetaObject::invokeMethod(this, [this] { emit changed(); }, Qt::QueuedConnection);
}

void Training::gameStatus(const QString& text)
{
    QMetaObject::invokeMethod(this, [this, text] {
        if (status_ == text)
            return;
        status_ = text;
        emit statusChanged();
    }, Qt::QueuedConnection);
}

void Training::gamePicking(int picking)
{
    QMetaObject::invokeMethod(this, [this, picking] {
        if (picking_ == picking)
            return;
        picking_ = picking;
        emit pickingChanged();
    }, Qt::QueuedConnection);
}

void Training::testSet(bool health, bool timer, bool run, int dummy, int side)
{
    health_ = health;
    timer_ = timer;
    run_ = run;
    dummy_ = dummy;
    side_ = side;
}

// --------------------------------------------------------------------------------------------------- the games' RAM

// Offsets are FBNeo's "All RAM" (the CPU's byte address 0x200000 + offset), of 16-bit words.
//
// Health is a word per player, 0 to its full value; the game draws the bar from it. MK1 keeps damage still to come
// off the bar in a second word (a point a frame), cleared too. MK2 draws each bar as an object it only ever makes
// shorter, a point a frame, until it is as long as the health word says: left alone it runs down to nothing while
// the health stays full, so its width (and for player 2, whose bar empties towards the right, its x) is written too.
//
// The round clock is no RAM variable: it is in the registers of the game's clock process. The games run on Williams'
// multitasking kernel; its active processes are a linked list of structs,
//     +0  link: the next struct's address in bits (0 ends the list), so its offset is (link - 0x01000000) / 8
//     +4  word: the process's id       +6  word: frames left to sleep
//     +8  SP    +12 A11    +16 A10    +20 A9    +24 A8    +28 the address it wakes at     (dwords)
// and the clock process keeps the tens digit in A11, the ones in A10, 11 in A9 and in A8 a count that runs from 11
// down to 1, three frames each: a second is 33 frames. Its struct is somewhere else from one boot to the next, so
// it is found by walking the list from its head. Keeping A8 at 11 stops the clock where it stands. The clock process
// lives only while a fight is on, which is also how a fight is told from every other screen: nothing is written
// outside one. (Each game also has two words with the clock's digits in fixed RAM: copies, writing them does nothing.)
//
// The run meter (MK3, UMK3) is the word after each player's health, 48 when full.
//
// The fighter select runs a process for each player still choosing, on the same list: its id is the player's, and
// while the player chooses it sleeps at one place in its loop (MK3 and UMK3 move to a second once the screen has
// settled), whatever the cursor does. The pick (an attack button, or UP + START's random select) sends it elsewhere at
// once: the picked fighter flashing, a random select's roulette; then it ends. So a player is still choosing while
// their process sleeps there. Each player's fighter word is the fighter under the cursor on the select screen and the
// one picked in the fight (14 bytes before the health in MK1 and MK2, 6 in MK3 and UMK3). MK1 has no random select.
// Found with a research harness (the app's training start in Python, the process list walked every frame, each grid
// searched move by move), for the sets' own ROM revisions, as HoldSelectClock's.
struct Trainer::GameRam {
    const char* set;
    uint32_t health[2];
    uint16_t healthFull;
    uint32_t pending[2];  // MK1: damage still to be taken off (0: the game has none)
    struct Word {
        uint32_t offset;
        uint16_t value;
    } bar[2][2];          // MK2: each player's bar object, the words to keep and their values when full
    uint32_t run[2];
    uint16_t runFull;
    uint32_t processes;   // the head of the active process list
    uint16_t clockId;
    uint32_t wins[2], battle;  // rounds won, and the battle number (GameSession's RoundRam and StageRam)
    uint16_t selectId[2];      // the fighter select: each player's select process
    uint32_t choosing[2];      // where it sleeps while its player chooses (its saved A7; 0: no second place)
    uint32_t fighter[2];       // each player's fighter
    bool random;               // UP + START picks a random fighter
};

namespace {

const Trainer::GameRam kGames[] = {
    {"mk", {0xA260, 0xA2BC}, 0xA1, {0xA262, 0xA2BE}, {}, {0, 0}, 0, 0xA664, 0x7000, {0xA264, 0xA2C0}, 0xA344,
     {0x6000, 0x6001}, {0xFFDB6C70, 0}, {0xA252, 0xA2AE}, false},
    {"mk2", {0xC05E, 0xC1D8}, 0xA1, {0, 0}, {{{0xBCA0, 0xA1}, {0, 0}}, {{0xBC88, 0xA1}, {0xBC84, 0xD7}}}, {0, 0}, 0,
     0xD1C6, 0x0003, {0xC36E, 0xC370}, 0xC368, {0x000A, 0x000B}, {0xFF8966A0, 0}, {0xC050, 0xC1CA}, true},
    {"mk3", {0xC148, 0xC2BE}, 0xA6, {0, 0}, {}, {0xC14A, 0xC2C0}, 0x30, 0xD372, 0x0003, {0xC458, 0xC45A}, 0xC452,
     {0x000A, 0x000B}, {0xFF9EC870, 0xFF9EC8D0}, {0xC142, 0xC2B8}, true},
    {"umk3", {0xC14C, 0xC2C2}, 0xA6, {0, 0}, {}, {0xC14E, 0xC2C4}, 0x30, 0xD414, 0x0005, {0xC462, 0xC464}, 0xC45C,
     {0x000B, 0x000C}, {0xFFA6C760, 0xFFA6C7C0}, {0xC146, 0xC2BC}, true},
};

constexpr uint32_t kRamBase = 0x200000;    // the CPU's byte address of "All RAM" offset 0
constexpr uint32_t kRamBits = 0x01000000;  // and its address in bits, as the games' pointers have it
constexpr uint32_t kRamSize = 0x80000;
// START held this long switches sides (the game has no use for START once both players are in)
constexpr int kSwitchHold = 30;
// the battle number away from the match's for this long: the match is over (the next one, or no game at all)
constexpr int kOverFrames = 20;

// tests: player 1's moves by frame, a few seconds of each: walking in with punches, uppercuts, jump kicks, sweeps
// and roundhouses, and running in (MK3). side 1: mirrored, for the player on the right
uint16_t Attack(uint64_t f, int side)
{
    const int kind = int((f / 300) % 5), t = int(f % 60);
    const uint16_t fwd = side == 0 ? pad::Right : pad::Left, back = side == 0 ? pad::Left : pad::Right;
    uint16_t b = 0;
    switch (kind) {
    case 0:
        if (t < 36)
            b = fwd;
        else if ((t >= 36 && t < 39) || (t >= 44 && t < 47))
            b = pad::HighPunch;
        else if (t >= 52 && t < 55)
            b = pad::LowPunch;
        break;
    case 1:
        b = t < 50 ? pad::Down : fwd;
        if (t >= 20 && t < 24)
            b |= pad::HighPunch;
        break;
    case 2:
        if (t < 6)
            b = pad::Up | fwd;
        else if (t >= 22 && t < 26)
            b = pad::HighKick;
        else if (t >= 45 && t < 49)
            b = pad::LowKick;
        break;
    case 3:
        if (t < 20)
            b = fwd;
        else if (t >= 24 && t < 30)
            b = back | pad::LowKick;
        else if (t >= 44 && t < 50)
            b = back | pad::HighKick;
        break;
    default:
        if (t < 40)
            b = fwd | pad::Run;
        else if (t % 4 < 2 && t < 56)
            b = pad::HighPunch;
        break;
    }
    return b;
}

// tests: moves on the fighter select from where each cursor starts (R right, L left, D down, each pressed 4 frames and
// let go 12) and the fighter word each ends on, from the research harness's search of each grid. MK3's 14 is Smoke;
// UMK3's 17, 20 and 21 are Mileena, Ermac and Classic Sub-Zero: the hidden fighters the app unlocks
struct TestPick {
    const char* moves;
    int fighter;
};
struct TestPicks {
    const char* set;
    int fighters;  // the fighter words go from 0 to this, less one
    TestPick p1[2], p2[2];
    TestPick controller2;  // player 2's, by the second controller
};
const TestPicks kTestPicks[] = {
    {"mk", 7, {{"DR", 3}, {"RD", 4}}, {{"LD", 2}, {"LL", 0}}, {"R", 6}},
    {"mk2", 12, {{"DRR", 4}, {"DD", 5}}, {{"DLL", 6}, {"DD", 7}}, {"L", 2}},
    {"mk3", 15, {{"DD", 7}, {"DRR", 14}}, {{"DLL", 14}, {"DD", 10}}, {"L", 0}},
    {"umk3", 22, {{"RDD", 7}, {"RDR", 17}}, {{"LDLL", 20}, {"LDD", 9}}, {"LDL", 21}},
};

}  // namespace

// ------------------------------------------------------------------------------------------------------ the trainer

Trainer::Trainer(EmuCore& core, const QString& set, std::function<void()> newStage)
    : core_(core), newStage_(std::move(newStage)), opt_(Training::instance())
{
    for (const GameRam& g : kGames)
        if (set == QLatin1String(g.set))
            ram_ = &g;
    opt_->gameRecorded(false);
    opt_->gameStatus(QString());
    opt_->gamePicking(Training::PickingNone);
}

Trainer::~Trainer()
{
    opt_->gameRecorded(false);
    opt_->gameStatus(QString());
    opt_->gamePicking(Training::PickingNone);
}

uint16_t Trainer::word(uint32_t offset) const { return core_.cpuReadWord(kRamBase + offset); }
void Trainer::put(uint32_t offset, uint16_t v) const { core_.cpuWriteWord(kRamBase + offset, v); }
uint32_t Trainer::dword(uint32_t offset) const { return uint32_t(word(offset)) | uint32_t(word(offset + 2)) << 16; }

void Trainer::scan()
{
    clock_ = 0;
    choosing_[0] = choosing_[1] = false;
    uint32_t link = dword(ram_->processes);
    for (int n = 0; n < 128; n++) {
        if (link < kRamBits + 8 * 2 || link >= kRamBits + kRamSize * 8 || link % 16 != 0)
            break;
        const uint32_t p = (link - kRamBits) / 8;
        if (p + 32 > kRamSize)
            break;
        const uint16_t id = word(p + 4);
        if (clock_ == 0 && id == ram_->clockId && dword(p + 20) == 11 && dword(p + 12) <= 9 && dword(p + 16) <= 9) {
            const uint32_t count = dword(p + 24);
            if (count >= 1 && count <= 11)
                clock_ = p;
        }
        for (int k = 0; k < 2; k++) {
            if (id != ram_->selectId[k])
                continue;
            const uint32_t wake = dword(p + 28);
            if (wake == ram_->choosing[0] || (ram_->choosing[1] != 0 && wake == ram_->choosing[1]))
                choosing_[k] = true;
        }
        link = dword(p);
    }
}

void Trainer::showPicking()
{
    const int side = opt_->side();
    const int picking = choosing_[side]       ? Training::PickingYours
                        : choosing_[1 - side] ? Training::PickingDummy
                                              : Training::PickingNone;
    if (picking != picking_) {
        picking_ = picking;
        opt_->gamePicking(picking);
    }
}

void Trainer::joined()
{
    select_.resize(core_.stateSize());
    select_.resize(core_.saveState(select_.data(), uint32_t(select_.size())));
    matchOn_ = ram_ && word(ram_->battle) == 1;
    if (ram_)
        scan();
    showPicking();
}

void Trainer::backToSelect()
{
    if (select_.empty())
        return;
    if (recording_)
        endRecording();
    core_.loadState(select_.data(), uint32_t(select_.size()));
    // the state has the game's random numbers too: a few frames, not the same number each time, move them on
    const int more = int(PlayRandom() % 60);
    for (int i = 0; i < more; i++) {
        core_.setPads(0, 0);
        core_.runFrame(false);
    }
    if (newStage_)
        newStage_();
    clock_ = 0;
    overFrames_ = 0;
    tapeAt_ = 0;
    if (ram_)
        scan();  // both players choose again: the first controller's next frame goes to the player's own cursor
}

void Trainer::endRecording()
{
    recording_ = false;
    tapeAt_ = 0;
    opt_->gameRecorded(!tape_.empty());
    opt_->gameStatus(QString());
}

uint16_t Trainer::dummyPad(int how)
{
    switch (how) {
    case Training::Crouch: return pad::Down;
    case Training::Jump: return frame_ % 60 < 4 ? pad::Up : 0;
    case Training::Block: return pad::Block;
    case Training::CrouchBlock: return pad::Down | pad::Block;
    case Training::Playback:
        if (tape_.empty())
            return 0;
        if (tapeAt_ >= tape_.size())
            tapeAt_ = 0;
        return tape_[tapeAt_++];
    default: return 0;
    }
}

void Trainer::pads(uint16_t pad0, uint16_t pad1, uint16_t& p1, uint16_t& p2)
{
    if (pad0 & pad::Start) {
        if (++startHeld_ == kSwitchHold)
            opt_->gameSwitchedSides();
    } else {
        startHeld_ = 0;
    }
    // The fighter select (scan): the first controller moves the player's own cursor while they choose, then the
    // dummy's. What is down as it moves on (the press that picked, START held to switch sides) stays out of the game
    // until let go: it would pick the dummy's fighter at once.
    const int side = opt_->side();
    const int pickFor = choosing_[side] ? side : choosing_[1 - side] ? 1 - side : -1;
    if (pickFor != pickFor_) {
        pickFor_ = pickFor;
        held_ = pad0;
    }
    held_ &= pad0;
    pad0 &= uint16_t(~held_);
    if (pickFor >= 0) {
        // START goes in here, for UP + START, the games' random select (START alone does nothing on this screen);
        // coins never. CONTROLLER 2 moves the dummy's cursor as well, before the player's own pick or after it
        uint16_t pick[2] = {0, 0};
        pick[pickFor] = uint16_t(pad0 & ~pad::Coin);
        if (opt_->dummy() == Training::Controller2)
            pick[1 - side] |= uint16_t(pad1 & ~pad::Coin);
        p1 = pick[0];
        p2 = pick[1];
        frame_++;
        return;
    }
    // both players are in for good: no coins, no START
    pad0 &= uint16_t(~(pad::Start | pad::Coin));
    pad1 &= uint16_t(~(pad::Start | pad::Coin));
    uint16_t me = pad0, dummy = 0;
    const int how = opt_->dummy();
    if (recording_) {
        // the first controller plays the dummy, and the player's own fighter stands
        me = 0;
        dummy = pad0;
        tape_.push_back(pad0);
        if (int(tape_.size()) >= Training::kRecordFrames)
            endRecording();
        else if (tape_.size() % 11 == 1)
            opt_->gameStatus(QStringLiteral("RECORDING THE DUMMY  %1")
                                 .arg((Training::kRecordFrames - int(tape_.size())) / 55 + 1));
    } else if (how == Training::Controller2) {
        dummy = pad1;
    } else if (clock_ != 0) {
        dummy = dummyPad(how);  // only in a fight: on the fighter select DOWN and BLOCK would choose for it
    }
    if (opt_->side() == 0) {
        p1 = me;
        p2 = dummy;
    } else {
        p1 = dummy;
        p2 = me;
    }
    frame_++;
}

void Trainer::refill() const
{
    if (opt_->health()) {
        for (int p = 0; p < 2; p++) {
            put(ram_->health[p], ram_->healthFull);
            if (ram_->pending[p])
                put(ram_->pending[p], 0);
            for (const GameRam::Word& w : ram_->bar[p])
                if (w.offset)
                    put(w.offset, w.value);
        }
    }
    if (opt_->timerHeld())
        put(clock_ + 24, 11);
    if (opt_->run() && ram_->run[0]) {
        put(ram_->run[0], ram_->runFull);
        put(ram_->run[1], ram_->runFull);
    }
}

void Trainer::keepAhead() const
{
    if (ram_ && clock_ != 0)
        refill();
}

void Trainer::afterFrame()
{
    if (ram_) {
        scan();
        if (clock_ != 0) {
            for (int p = 0; p < 2; p++) {
                lowHealth_[p] = std::min(lowHealth_[p], int(word(ram_->health[p])));
                if (ram_->run[p])
                    lowRun_[p] = std::min(lowRun_[p], int(word(ram_->run[p])));
            }
            refill();
        }
        // The join left the battle number at 1, and it stays there for the whole match. With the refills off a
        // match can end: the winner goes on to the next (2), or after a draw nobody does (0). Either way training
        // goes back to its fighter select, both players in.
        if (matchOn_ && word(ram_->battle) != 1) {
            if (++overFrames_ >= kOverFrames)
                backToSelect();
        } else {
            overFrames_ = 0;
        }
    }
    if (opt_->takeReselect())
        backToSelect();
    if (opt_->takeRecord()) {
        if (recording_) {
            endRecording();
        } else {
            recording_ = true;
            tape_.clear();
        }
    }
    showPicking();
}

// ----------------------------------------------------------------------------------------------------------- tests

bool Trainer::testing() const { return opt_->test().on; }

bool Trainer::runTest(const std::atomic<bool>& stop, const std::function<void()>& gameFrame)
{
    const Training::Test& t = opt_->test();
    FILE* log = t.log.isEmpty() ? nullptr : _wfopen(reinterpret_cast<const wchar_t*>(t.log.utf16()), L"w");
    if (!log)
        log = stdout;
    if (!t.shots.isEmpty())
        QDir().mkpath(t.shots);
    const TestPicks* picks = nullptr;
    for (const TestPicks& p : kTestPicks)
        if (ram_ && qstrcmp(p.set, ram_->set) == 0)
            picks = &p;
    if (!ram_ || !picks) {
        fprintf(log, "RESULT FAILED: no training RAM known for this game\n");
        if (log != stdout)
            fclose(log);
        return true;
    }
    static const char* const kDummy[] = {"stand", "crouch", "jump", "block", "crouch-block", "controller2", "playback"};
    uint64_t f = 0;  // frames played by this script
    bool ok = true;
    QStringList failures;
    auto fail = [&](const QString& why) {
        ok = false;
        failures << why;
        fprintf(log, "  FAILED: %s\n", qPrintable(why));
    };
    auto resetLows = [&] {
        for (int p = 0; p < 2; p++) {
            lowHealth_[p] = ram_->healthFull;
            lowRun_[p] = ram_->runFull;
        }
    };
    // a frame as the game loop runs one: the controllers through pads, then afterFrame and the loop's own
    // (HoldSelectClock)
    auto step = [&](uint16_t pad0, uint16_t pad1, bool draw = false) {
        uint16_t p1 = 0, p2 = 0;
        pads(pad0, pad1, p1, p2);
        core_.setPads(p1, p2);
        core_.runFrame(draw);
        afterFrame();
        if (gameFrame)
            gameFrame();
        f++;
    };
    auto shot = [&](const QString& name) {
        if (t.shots.isEmpty())
            return;
        step(0, 0, true);
        QImage img(core_.width(), core_.height(), QImage::Format_RGB32);
        for (int y = 0; y < core_.height(); y++) {
            const uint32_t* s = reinterpret_cast<const uint32_t*>(core_.video() + size_t(y) * core_.pitch());
            uint32_t* d = reinterpret_cast<uint32_t*>(img.scanLine(y));
            for (int x = 0; x < core_.width(); x++)
                d[x] = s[x] | 0xFF000000u;
        }
        img.save(t.shots + QLatin1Char('/') + name + QStringLiteral(".png"));
    };
    auto line = [&](const char* what) {
        const int clock = clock_ ? int(dword(clock_ + 12) * 10 + dword(clock_ + 16)) : -1;
        fprintf(log, "f=%-6llu %-22s dummy=%-12s side=%d fight=%d clock=%-3d health=%d/%d lowest=%d/%d",
                (unsigned long long)f, what, kDummy[opt_->dummy()], opt_->side(), clock_ ? 1 : 0, clock,
                int(word(ram_->health[0])), int(word(ram_->health[1])), lowHealth_[0], lowHealth_[1]);
        if (ram_->run[0])
            fprintf(log, " run=%d/%d lowest=%d/%d", int(word(ram_->run[0])), int(word(ram_->run[1])), lowRun_[0],
                    lowRun_[1]);
        fprintf(log, " wins=%d/%d battle=%d fighters=%d/%d\n", int(word(ram_->wins[0]) & 0xFF),
                int(word(ram_->wins[1]) & 0xFF), int(word(ram_->battle)), int(word(ram_->fighter[0])),
                int(word(ram_->fighter[1])));
        fflush(log);
    };
    // a cursor's moves (TestPick), by the first controller or the second
    auto moves = [&](const char* m, bool second) {
        for (const char* c = m; *c && !stop.load(); c++) {
            const uint16_t d = *c == 'R' ? pad::Right : *c == 'L' ? pad::Left : *c == 'D' ? pad::Down : pad::Up;
            for (int i = 0; i < 4; i++)
                step(second ? 0 : d, second ? d : 0);
            for (int i = 0; i < 12; i++)
                step(0, 0);
        }
    };
    // A fighter select played as a player plays it. The first controller moves the player's own cursor and picks with
    // HIGH PUNCH, held on as the cursor goes over to the dummy's (it must not pick there too); then the dummy's: its
    // moves and LOW KICK, or UP + START, the random select. With CONTROLLER 2 the second controller moves the dummy's
    // cursor and picks before the player does. The fight must start with the fighters picked.
    struct Plan {
        const char* name;
        const TestPick* own;    // the player's own moves and fighter
        const TestPick* dummy;  // the dummy's
        bool random;            // the dummy's by UP + START (MK1, which has no random select: nothing, then its moves)
        bool controller2;       // the dummy's by the second controller
        bool switchSides;       // START held on the select screen first: the player is the other player
        int wait;               // frames between the player's own pick and the dummy's: nothing may pick meanwhile
    };
    static const char* const kPicking[] = {"none", "yours", "the dummy's"};
    auto select = [&](const Plan& pl) {
        for (int i = 0; i < 20; i++)
            step(0, 0);
        if (pl.switchSides) {
            const int before = opt_->side();
            for (int i = 0; i < kSwitchHold + 2; i++)
                step(pad::Start, 0);
            for (int i = 0; i < 10; i++)
                step(0, 0);
            fprintf(log, "  START held on the fighter select: side %d, both still choosing: %s\n", opt_->side(),
                    choosing_[0] && choosing_[1] ? "yes" : "no");
            if (opt_->side() == before)
                fail(QStringLiteral("%1: holding START did not switch sides").arg(QLatin1String(pl.name)));
        }
        const int own = opt_->side(), other = 1 - own;
        const int dummyFrom = int(word(ram_->fighter[other]));
        fprintf(log, "%s: you are player %d, the dummy player %d; picking %s\n", pl.name, own + 1, other + 1,
                kPicking[picking_]);
        if (!choosing_[0] || !choosing_[1] || picking_ != Training::PickingYours)
            fail(QStringLiteral("%1: the select screen does not start with both choosing, the player's own first")
                     .arg(QLatin1String(pl.name)));
        int want[2] = {-1, -1};  // the fighters the fight must have (-1: any one, a random select's)
        if (pl.controller2) {
            moves(pl.dummy->moves, true);
            const int cursor = int(word(ram_->fighter[other]));
            for (int i = 0; i < 4; i++)
                step(0, pad::LowKick);
            for (int i = 0; i < 40; i++)
                step(0, 0);
            want[other] = pl.dummy->fighter;
            fprintf(log, "  the dummy's by the second controller: moves %s, fighter %d, picked: %s; picking %s\n",
                    pl.dummy->moves, cursor, choosing_[other] ? "no" : "yes", kPicking[picking_]);
            if (cursor != pl.dummy->fighter)
                fail(QStringLiteral("%1: the second controller's cursor is on %2, not %3")
                         .arg(QLatin1String(pl.name)).arg(cursor).arg(pl.dummy->fighter));
            if (choosing_[other] || !choosing_[own] || picking_ != Training::PickingYours)
                fail(QStringLiteral("%1: the second controller did not pick the dummy's fighter (or picked the "
                                    "player's)").arg(QLatin1String(pl.name)));
        }
        moves(pl.own->moves, false);
        const int ownCursor = int(word(ram_->fighter[own]));
        const int otherCursor = int(word(ram_->fighter[other]));
        for (int i = 0; i < 10; i++)
            step(pad::HighPunch, 0);
        for (int i = 0; i < 30; i++)
            step(0, 0);
        want[own] = pl.own->fighter;
        fprintf(log, "  yours: moves %s, fighter %d, picked: %s; picking %s\n", pl.own->moves, ownCursor,
                choosing_[own] ? "no" : "yes", kPicking[picking_]);
        if (ownCursor != pl.own->fighter)
            fail(QStringLiteral("%1: the player's cursor is on %2, not %3")
                     .arg(QLatin1String(pl.name)).arg(ownCursor).arg(pl.own->fighter));
        if (!pl.controller2 && otherCursor != dummyFrom)
            fail(QStringLiteral("%1: the player's moves moved the dummy's cursor").arg(QLatin1String(pl.name)));
        if (choosing_[own])
            fail(QStringLiteral("%1: the player's own fighter was not picked").arg(QLatin1String(pl.name)));
        if (!pl.controller2) {
            if (!choosing_[other] || picking_ != Training::PickingDummy)
                fail(QStringLiteral("%1: after the player's pick the dummy's fighter is not next (or the held button "
                                    "picked it)").arg(QLatin1String(pl.name)));
            for (int i = 0; i < pl.wait && !stop.load(); i++)
                step(0, 0);
            if (pl.wait > 0) {
                fprintf(log, "  %d frames on (the countdown is 960), the dummy's fighter still to pick: %s\n",
                        pl.wait, choosing_[other] ? "yes" : "no");
                if (!choosing_[other])
                    fail(QStringLiteral("%1: something picked the dummy's fighter").arg(QLatin1String(pl.name)));
            }
            shot(QStringLiteral("%1-0-dummys-pick-%2").arg(QLatin1String(ram_->set)).arg(own + 1));
            bool byMoves = true;
            if (pl.random) {
                for (int i = 0; i < 6; i++)
                    step(pad::Up, 0);
                for (int i = 0; i < 4; i++)
                    step(pad::Up | pad::Start, 0);
                step(0, 0);
                const bool picked = !choosing_[other];
                fprintf(log, "  the dummy's: UP + START: %s\n", picked ? "a random select" : "nothing");
                if (ram_->random) {
                    byMoves = false;
                    if (!picked)
                        fail(QStringLiteral("%1: UP + START did not pick at random").arg(QLatin1String(pl.name)));
                } else if (picked) {
                    fail(QStringLiteral("%1: UP + START picked in a game without a random select")
                             .arg(QLatin1String(pl.name)));
                } else {
                    for (int i = 0; i < 30; i++)
                        step(0, 0);
                }
            }
            if (byMoves && choosing_[other]) {
                moves(pl.dummy->moves, false);
                const int cursor = int(word(ram_->fighter[other]));
                for (int i = 0; i < 4; i++)
                    step(pad::LowKick, 0);
                step(0, 0);
                want[other] = pl.dummy->fighter;
                fprintf(log, "  the dummy's: moves %s, fighter %d, picked: %s\n", pl.dummy->moves, cursor,
                        choosing_[other] ? "no" : "yes");
                if (cursor != pl.dummy->fighter)
                    fail(QStringLiteral("%1: the dummy's cursor is on %2, not %3")
                             .arg(QLatin1String(pl.name)).arg(cursor).arg(pl.dummy->fighter));
                if (word(ram_->fighter[own]) != uint16_t(pl.own->fighter))
                    fail(QStringLiteral("%1: the dummy's moves changed the player's fighter")
                             .arg(QLatin1String(pl.name)));
            }
        }
        // the fight, with the fighters picked
        int n = 0;
        for (; n < 1500 && clock_ == 0 && !stop.load(); n++)
            step(0, 0);
        const int got[2] = {int(word(ram_->fighter[0])), int(word(ram_->fighter[1]))};
        fprintf(log, "  the fight %s %d frames later: player 1's fighter %d, player 2's %d (wanted %d and %d; "
                     "-1 any)\n", clock_ ? "on" : "NOT on", n, got[0], got[1], want[0], want[1]);
        if (clock_ == 0) {
            fail(QStringLiteral("%1: no fight after the picks").arg(QLatin1String(pl.name)));
            return;
        }
        if (picking_ != Training::PickingNone)
            fail(QStringLiteral("%1: a fight, and still picking").arg(QLatin1String(pl.name)));
        for (int p = 0; p < 2; p++)
            if (want[p] >= 0 ? got[p] != want[p] : got[p] >= picks->fighters)
                fail(QStringLiteral("%1: player %2's fighter is %3, not %4")
                         .arg(QLatin1String(pl.name)).arg(p + 1).arg(got[p]).arg(want[p]));
        for (int i = 0; i < 200 && !stop.load(); i++)  // the fight's start (its announcer)
            step(0, 0);
    };

    fprintf(log, "training test: %s, %d frames for each dummy\n", ram_->set, t.frames / 5);
    opt_->testSet(true, true, true, Training::Stand, 0);
    resetLows();
    line("fighter select");
    if (clock_ != 0)
        fail(QStringLiteral("a fight before the fighters were picked"));
    // the first: the player picks, the dummy's cursor waits longer than the select screen's countdown, then the
    // player picks the dummy's fighter (in MK3 and UMK3 a hidden one)
    select({"the first fighter select", &picks->p1[0], &picks->p2[0], false, false, false, 1100});
    line("fight on");
    if (clock_ == 0)
        fail(QStringLiteral("no fight after the picks"));
    const int clockAtStart = clock_ ? int(dword(clock_ + 12) * 10 + dword(clock_ + 16)) : -1;

    // each dummy, player 1 attacking, everything refilled
    const int each = std::max(600, t.frames / 5);
    for (int d = Training::Stand; d <= Training::CrouchBlock && !stop.load(); d++) {
        opt_->testSet(true, true, true, d, 0);
        resetLows();
        for (int i = 0; i < each && !stop.load(); i++) {
            step(Attack(f, 0), 0);
            if (i == each / 2 + 40)
                shot(QStringLiteral("%1-1-dummy-%2").arg(QLatin1String(ram_->set), QLatin1String(kDummy[d])));
            if ((i + 1) % 300 == 0) {
                line("attacking");
                const int clock = clock_ ? int(dword(clock_ + 12) * 10 + dword(clock_ + 16)) : -1;
                if (clock_ == 0)
                    fail(QStringLiteral("the fight ended"));
                else if (clock != clockAtStart)
                    fail(QStringLiteral("the clock moved: %1 to %2").arg(clockAtStart).arg(clock));
                if (lowHealth_[0] <= 0 || lowHealth_[1] <= 0)
                    fail(QStringLiteral("a health bar ran out"));
                if ((word(ram_->wins[0]) & 0xFF) || (word(ram_->wins[1]) & 0xFF) || word(ram_->battle) != 1)
                    fail(QStringLiteral("a round was won"));
                resetLows();
            }
        }
    }

    // a recording: the first controller plays the dummy (jumps), then the dummy repeats it
    opt_->testSet(true, true, true, Training::Stand, 0);
    opt_->record();
    step(0, 0);
    for (int i = 0; i < 200; i++)
        step(i % 50 < 4 ? pad::Up : i % 50 >= 30 ? pad::Down : 0, 0);
    opt_->record();
    step(0, 0);
    fprintf(log, "recorded %d frames, the dummy is now %s\n", int(tape_.size()), kDummy[opt_->dummy()]);
    if (opt_->dummy() != Training::Playback || tape_.size() != 201)
        fail(QStringLiteral("the recording did not become the dummy"));
    resetLows();
    for (int i = 0; i < 600 && !stop.load(); i++) {
        step(Attack(f, 0), 0);
        if (i == 215)
            shot(QStringLiteral("%1-2-dummy-playback").arg(QLatin1String(ram_->set)));
    }
    line("playback");

    // the other side: the first controller plays player 2, the dummy is player 1
    opt_->testSet(true, true, true, Training::Stand, 1);
    resetLows();
    for (int i = 0; i < 900 && !stop.load(); i++) {
        // walking in with punches, towards the left, then the right: the two may have changed places
        step(Attack(f % 300, i < 450 ? 1 : 0), 0);
        if (i == 380)
            shot(QStringLiteral("%1-3-switched-sides").arg(QLatin1String(ram_->set)));
    }
    line("sides switched");
    if (clock_ == 0 || lowHealth_[0] <= 0 || word(ram_->battle) != 1)
        fail(QStringLiteral("the fight ended with the sides switched"));
    if (lowHealth_[0] >= ram_->healthFull)
        fail(QStringLiteral("player 2's attacks never hit the dummy"));
    step(pad::Start, 0);
    for (int i = 0; i < kSwitchHold + 2; i++)
        step(pad::Start, 0);
    fprintf(log, "START held: side %d\n", opt_->side());
    if (opt_->side() != 0)
        fail(QStringLiteral("holding START did not switch sides"));

    // the run meter: both run to and fro, with the refill and without
    if (ram_->run[0]) {
        for (int on = 1; on >= 0 && !stop.load(); on--) {
            opt_->testSet(true, true, on != 0, Training::Controller2, 0);
            resetLows();
            for (int i = 0; i < 400; i++) {
                const bool right = (i / 40) % 2 == 0;
                step(uint16_t(pad::Run | (right ? pad::Right : pad::Left)),
                     uint16_t(pad::Run | (right ? pad::Left : pad::Right)));
            }
            line(on ? "running, refill on" : "running, refill off");
            if (on && (lowRun_[0] < ram_->runFull - 2 || lowRun_[1] < ram_->runFull - 2))
                fail(QStringLiteral("the run meter fell with its refill on"));
            if (!on && lowRun_[0] != 0)
                fail(QStringLiteral("the run meter did not empty with its refill off"));
        }
        for (int i = 0; i < 120; i++)
            step(0, 0);
    }

    // back to the fighter select (the pause menu's) and into another fight, twice: the dummy's fighter at random, then
    // by a second controller (CONTROLLER 2)
    for (int trip = 1; trip <= 2 && !stop.load(); trip++) {
        opt_->testSet(true, true, true, trip == 2 ? Training::Controller2 : Training::Stand, 0);
        opt_->backToSelect();
        step(0, 0);
        for (int i = 0; i < 30; i++)
            step(0, 0);
        line("back to fighter select");
        if (clock_ != 0)
            fail(QStringLiteral("still in the fight after back to fighter select"));
        shot(QStringLiteral("%1-4-select-again-%2").arg(QLatin1String(ram_->set)).arg(trip));
        if (trip == 1)
            select({"back to the fighter select, the dummy's at random", &picks->p1[1], &picks->p2[1], true, false,
                    false, 0});
        else
            select({"back to the fighter select, the dummy on CONTROLLER 2", &picks->p1[0], &picks->controller2,
                    false, true, false, 0});
        opt_->testSet(true, true, true, Training::Stand, 0);
        if (clock_ == 0)
            fail(QStringLiteral("no fight after back to fighter select"));
        resetLows();
        for (int i = 0; i < 900 && !stop.load(); i++) {
            step(Attack(f, 0), 0);
            if (i == 500)
                shot(QStringLiteral("%1-5-fight-again-%2").arg(QLatin1String(ram_->set)).arg(trip));
        }
        line("fight after select");
        if (clock_ == 0 || lowHealth_[1] <= 0 || word(ram_->battle) != 1)
            fail(QStringLiteral("the fight after back to fighter select ended"));
        if (lowHealth_[1] >= ram_->healthFull)
            fail(QStringLiteral("the attacks never hit the dummy after back to fighter select"));
    }

    // everything off: the clock runs and player 1 wins the match; training goes back to its fighter select by itself
    opt_->testSet(false, false, false, Training::Stand, 0);
    resetLows();
    {
        const uint64_t from = f;
        int lastClock = -2, wins = 0, endShots = 0;
        bool back = false, wasOver = false;
        uint64_t wonAt = 0;
        // player 1 attacks towards the right, and turns round after 600 frames without a hit: the two may have
        // changed places (a jump kick over the other)
        int towards = 0, lastHit = 0, dummyHealth = int(word(ram_->health[1]));
        for (int i = 0; i < 14000 && !stop.load() && !back; i++) {
            const int h = int(word(ram_->health[1]));
            if (h < dummyHealth)
                lastHit = i;
            dummyHealth = h;
            if (i - lastHit > 600) {
                towards = 1 - towards;
                lastHit = i;
            }
            step(Attack(f, towards) | (i % 97 < 3 ? pad::HighPunch : 0), 0);
            const int clock = clock_ ? int(dword(clock_ + 12) * 10 + dword(clock_ + 16)) : -1;
            if (i == 330) {
                line("refills off");
                if (clock >= clockAtStart)
                    fail(QStringLiteral("the clock stood still with everything off"));
                shot(QStringLiteral("%1-6-refills-off").arg(QLatin1String(ram_->set)));
            }
            const int w = int(word(ram_->wins[0]) & 0xFF);
            if (w != wins && w <= 3) {
                fprintf(log, "  player 1 has %d round%s at +%llu (clock %d)\n", w, w == 1 ? "" : "s",
                        (unsigned long long)(f - from), lastClock);
                wins = w;
                if (w == 2)
                    wonAt = f;
            }
            lastClock = clock;
            // the match's end, a picture a second: the winner's finisher plays before training takes over
            if (wins == 1 && clock_ != 0 && word(ram_->health[1]) == 0 && endShots == 0)
                endShots = 1;
            if (endShots > 0 && endShots++ % 55 == 0)
                shot(QStringLiteral("%1-6-end-%2")
                         .arg(QLatin1String(ram_->set))
                         .arg(endShots / 55, 2, 10, QLatin1Char('0')));
            if (overFrames_ > 0)
                wasOver = true;
            else if (wasOver && word(ram_->battle) == 1)
                back = true;  // the battle number left 1 and is 1 again: the select state was loaded
        }
        if (back) {
            fprintf(log, "  back on the fighter select by itself at +%llu, %llu frames after the second round\n",
                    (unsigned long long)(f - from), (unsigned long long)(wonAt ? f - wonAt : 0));
            for (int i = 0; i < 30; i++)
                step(0, 0);
            shot(QStringLiteral("%1-7-select-after-match").arg(QLatin1String(ram_->set)));
            // the player switches sides on the select screen (START held): their own fighter is player 2's, the
            // dummy's player 1's (in MK3 and UMK3 a hidden one)
            opt_->testSet(true, true, true, Training::Crouch, 0);
            select({"after the match, sides switched on the fighter select", &picks->p2[1], &picks->p1[1], false,
                    false, true, 0});
            resetLows();
            for (int i = 0; i < 600; i++)
                step(Attack(f, 1), 0);
            line("fight after a match");
            if (clock_ == 0 || word(ram_->battle) != 1)
                fail(QStringLiteral("no fight after the match's end"));
            shot(QStringLiteral("%1-8-fight-after-match").arg(QLatin1String(ram_->set)));
        } else if (!stop.load()) {
            line("refills off, no end");
            fail(QStringLiteral("the match never ended with everything off, or training did not go back to its "
                                "fighter select"));
        }
    }

    const bool stopped = stop.load();
    if (stopped)
        fprintf(log, "RESULT stopped\n");
    else if (ok)
        fprintf(log, "RESULT ok\n");
    else
        fprintf(log, "RESULT FAILED: %s\n", qPrintable(failures.join(QStringLiteral("; "))));
    fflush(log);
    if (log != stdout)
        fclose(log);
    return !stopped;
}
