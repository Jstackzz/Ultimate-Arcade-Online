#pragma once
// Training mode: player 1 against a dummy, with the fight kept going by writing the game's RAM after every frame
// (health, the round clock, MK3's run meter), a dummy the app plays, and a way back to the fighter select.
//
// Training is the options, as the pause menu shows them and settings.ini keeps them ([training]); Trainer is the
// game thread's side, made by GameSession for a game in mode "training": it knows where each game keeps what
// (tools/py's research: the tables in Training.cpp), plays the dummy and writes the RAM.
#include <QObject>
#include <QString>
#include <QStringList>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <vector>

class EmuCore;
class Settings;

class Training : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool health READ health WRITE setHealth NOTIFY changed)
    // the round clock stopped. A time-up with both health bars full is a draw, which ends the game for both players:
    // while health refills the clock is stopped whatever this says (timerHeld)
    Q_PROPERTY(bool timer READ timer WRITE setTimer NOTIFY changed)
    Q_PROPERTY(bool timerHeld READ timerHeld NOTIFY changed)
    Q_PROPERTY(bool run READ run WRITE setRun NOTIFY changed)  // MK3 and UMK3
    Q_PROPERTY(int dummy READ dummy WRITE setDummy NOTIFY changed)
    Q_PROPERTY(QStringList dummyNames READ dummyNames NOTIFY changed)  // what dummy can be now, by its number
    Q_PROPERTY(int side READ side WRITE setSide NOTIFY changed)  // the player the first controller plays: 0 or 1
    Q_PROPERTY(bool recorded READ recorded NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)  // over the game: "RECORDING 7"

public:
    enum Dummy { Stand, Crouch, Jump, Block, CrouchBlock, Controller2, Playback, DummyCount };
    static constexpr int kRecordFrames = 547;  // 10 s

    explicit Training(Settings* settings, QObject* parent = nullptr);
    static Training* instance();

    bool health() const { return health_.load(); }
    bool timer() const { return timer_.load(); }
    bool timerHeld() const { return health_.load() || timer_.load(); }
    bool run() const { return run_.load(); }
    int dummy() const { return dummy_.load(); }
    int side() const { return side_.load(); }
    bool recorded() const { return recorded_.load(); }
    QString status() const { return status_; }
    QStringList dummyNames() const;
    void setHealth(bool v);
    void setTimer(bool v);
    void setRun(bool v);
    void setDummy(int v);
    void setSide(int v);

    Q_INVOKABLE void switchSides() { setSide(1 - side()); }
    // the next (step 1) or the one before (-1) of what the dummy can be
    Q_INVOKABLE void stepDummy(int step);
    // asked of the running game: its fighter select again; the first controller plays the dummy for up to 10 s (ended
    // sooner by asking again), which it then repeats
    Q_INVOKABLE void backToSelect() { reselect_ = true; }
    Q_INVOKABLE void record() { record_ = true; }

    // --training-test (main.cpp): the next training game plays by a script, without a window, writes log and stops
    struct Test {
        bool on = false;
        int frames = 6000;
        QString log, shots;
    };
    void setTest(const Test& t) { test_ = t; }
    const Test& test() const { return test_; }

    // the game thread's
    bool takeReselect() { return reselect_.exchange(false); }
    bool takeRecord() { return record_.exchange(false); }
    void gameSwitchedSides();              // START held: as switchSides, from the game thread
    void gameRecorded(bool any);           // a recording ended: the dummy plays it
    void gameStatus(const QString& text);
    // a test's own options, never kept
    void testSet(bool health, bool timer, bool run, int dummy, int side);

signals:
    void changed();
    void statusChanged();

private:
    void keep(const char* key, const QVariant& v);
    Settings* settings_;
    std::atomic<bool> health_{true}, timer_{true}, run_{true}, recorded_{false};
    std::atomic<int> dummy_{Stand}, side_{0};
    std::atomic<bool> reselect_{false}, record_{false};
    QString status_;
    Test test_;
};

class Trainer {
public:
    // newStage: writes a random versus stage (GameSession's StageRam), for the fight after a back to fighter select
    Trainer(EmuCore& core, const QString& set, std::function<void()> newStage);
    ~Trainer();
    bool known() const { return ram_ != nullptr; }

    // the join is done, both players on the fighter select: this state is "back to fighter select"
    void joined();
    // a frame's inputs: the two controllers as the players pressed them (RUN folded for games without one), to the
    // two players of the game
    void pads(uint16_t pad0, uint16_t pad1, uint16_t& p1, uint16_t& p2);
    // after each frame: the RAM writes, and what was asked for (back to fighter select, a recording)
    void afterFrame();

    bool testing() const;
    // --training-test: plays the whole script; false when stopped
    bool runTest(const std::atomic<bool>& stop);

    struct GameRam;

private:
    uint32_t findClock() const;
    void backToSelect();
    uint16_t dummyPad(int how);
    void endRecording();
    uint16_t word(uint32_t offset) const;
    void put(uint32_t offset, uint16_t v) const;
    uint32_t dword(uint32_t offset) const;

    EmuCore& core_;
    const GameRam* ram_ = nullptr;
    std::function<void()> newStage_;
    Training* opt_;
    std::vector<uint8_t> select_;      // the state at the end of the join
    uint64_t frame_ = 0;
    uint32_t clock_ = 0;               // the clock process (its "All RAM" offset) after the last frame: 0 no fight
    int startHeld_ = 0;                // frames START has been down
    bool matchOn_ = false;             // the join left a match on (the battle number 1)
    int overFrames_ = 0;               // frames the battle number has been another
    bool recording_ = false;
    std::vector<uint16_t> tape_;
    size_t tapeAt_ = 0;
    int lowHealth_[2] = {0, 0}, lowRun_[2] = {0, 0};  // tests: the least seen after a frame, before the refill
};
