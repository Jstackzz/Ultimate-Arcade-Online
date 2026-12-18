#pragma once
// One running game: the emulation core on its own thread, paced to the board's frame rate, its sound through SDL,
// its pictures handed to GameView. Modes: "preview" (the attract mode behind the menus: no input, quiet), "arcade"
// (player 1's controller and keyboard), "versus" (two controllers), "training" (against a dummy: Training.h), "net"
// (rollback against another PC, Direct Connect) and "link" (an online match the server set up: MatchController drives
// it through GameProcess; a lobby match's spectator watches one the same way, from both players' feeds).
#include <QImage>
#include <QMutex>
#include <QObject>
#include <QString>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

class InputHub;
struct NetConfig;
namespace feed {
class WatchFeed;
}

// the newest picture, from the game thread to the renderer
class FrameBox {
public:
    quint64 put(const uint8_t* src, int w, int h, int pitch);  // its serial
    // copies the picture when it is newer than serial; false when nothing new came
    bool take(QImage& out, quint64& serial);

private:
    QMutex m_;
    QImage img_;
    quint64 serial_ = 0;
};

// A random number for local play's own choices (Training's and Versus' stages, Training's frames after "back to
// fighter select"), on the game thread. Tests (MKA_TEST_SEED=<number>) make them the same in every run
quint32 PlayRandom();

// --runahead-test: local play by a script (both players' inputs from the frame number, as --net-test's), without a
// window or sound, so runs with run-ahead 0 to 3 can be compared: what each frame did and what it cost
struct LocalTest {
    int frames = 3000;
    int ahead = 0;       // run-ahead frames for this run
    bool paced = true;   // at the board's own rate, as a player has it (else as fast as it goes)
    struct Frame {
        uint16_t p1 = 0, p2 = 0;        // the inputs the real frame ran with
        uint32_t audio = 0, shown = 0;  // the hash of its sound, and of the picture shown
        float work = 0;                 // ms from reading the controllers to the real state back (all of a tick)
        float real = 0, save = 0, ahead = 0, load = 0;  // ms of its parts: the real frame, the save, the frames run
                                                        // ahead, the load
        bool late = false;              // the tick ended after its frame's time was up
    };
    struct Out {
        std::vector<Frame> frames;
        std::vector<std::pair<uint64_t, uint32_t>> states;  // the real state's hash every 300 frames
        uint32_t stateBytes = 0;
        double fps = 0;
    };
    std::shared_ptr<Out> out = std::make_shared<Out>();
};

// An online match the server set up, from MatchController's start line (mk3d-rollback docs/PROTOCOL.md 3.3)
struct LinkStart {
    QString set;
    QString mode = QStringLiteral("kombat");  // or "sparring", Online Practice: no result, it runs until one leaves
    int side = 1;
    int localPort = 7101;
    QString peer;  // ip:port
    int delay = 2;
    QString match;       // its id, echoed in its status lines
    QString sessionDir;  // its game.log goes there
    QString p1Name, p2Name;
    bool seeded = false;  // the server's seed for this match, the same on both PCs (start's seed=)
    quint32 seed = 0;
    // a lobby match: its game writes what its spectators need (linkFeed; start's feed=). watch: a spectator's game,
    // which plays the match from both players' feeds (watchFeed; start's watch=1) and sends nothing
    bool feed = false;
    bool watch = false;
};

class GameSession : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool running READ running NOTIFY stateChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY stateChanged)
    Q_PROPERTY(QString set READ set NOTIFY stateChanged)
    Q_PROPERTY(QString mode READ mode NOTIFY stateChanged)
    Q_PROPERTY(bool linkActive READ linkActive NOTIFY stateChanged)
    Q_PROPERTY(QString linkNames READ linkNames NOTIFY stateChanged)
    // the online match is a lobby match this player watches; while its game catches up with the players (a late
    // viewer, undrawn), how far, 0 to 100 (-1: live)
    Q_PROPERTY(bool watching READ watching NOTIFY stateChanged)
    Q_PROPERTY(int catchUp READ catchUp NOTIFY netChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QString netStatus READ netStatus NOTIFY netChanged)
    Q_PROPERTY(int netPing READ netPing NOTIFY netChanged)
    Q_PROPERTY(int netRollback READ netRollback NOTIFY netChanged)

public:
    explicit GameSession(InputHub* input, QObject* parent = nullptr);
    ~GameSession() override;

    Q_INVOKABLE void play(const QString& set, const QString& mode);
    // rollback netplay against another copy of this app: side 1 or 2, the peer as host:port
    Q_INVOKABLE void playNet(const QString& set, int side, int localPort, const QString& peer, int delay);
    // --net-test: scripted inputs for frames frames, the state's hash every 300 frames into log. join: the match's
    // power-on and join first; seed: the stage's ("swap" swaps one as Direct Connect does; empty: the game's own);
    // shots: a folder for side 1's picture at each checkpoint
    void playNetTest(const QString& set, int side, int localPort, const QString& peer, int delay, int frames,
                     const QString& log, bool join = false, const QString& seed = QString(),
                     const QString& shots = QString());
    // an online match the server set up; returns its number, which its status lines (linkStatus) carry. Its game
    // reports what the protocol's game process would: starting, in_match, result, desync, disconnected, error. With
    // start.watch, a lobby match this player watches: its game waits for both players' feeds (watchFeed), plays the
    // match from their start, catching up undrawn when far behind, and checks its state against theirs
    quint64 playLink(const LinkStart& start);
    // a watched match's feeds: whole packets, each after its u16 length (FeedLink's stream), in any order, again or not
    void watchFeed(quint64 link, const QByteArray& packets);
    // the match is over for the server: its game plays the match's end (the winner's finisher) a few seconds more,
    // then stops, and its status is "ready" (back at the hold point: this app's menus)
    void parkLink(quint64 link);
    // the match's game closes now and says nothing more (its GameProcess quit)
    void dropLink(quint64 link);
    // tests: what the local player presses in an online match comes from a script ("attack": walk in and punch,
    // "attack@<frame>": the same from that frame on, "idle": pick a fighter, then stand), so two copies can play a
    // whole match by themselves
    void setAutoplay(const QString& how) { autoplay_ = how; }
    // tests: each online match's state hash every 300 frames goes to this file (played or watched), as --net-test's
    void setHashLog(const QString& path) { hashLog_ = path; }
    // run-ahead in local play, 0 to Settings::kMaxRunAhead frames (Settings' runAhead; a change applies from the next
    // frame). Online matches, spectating and the tests' netplay never run ahead
    void setRunAhead(int frames) { runAhead_ = frames; }
    int runAhead() const { return runAhead_.load(); }
    // --runahead-test: mode ("arcade", "versus", "training") by a script, run-ahead as the test says; ended("test
    // finished") after its frames, test.out filled
    void playLocalTest(const QString& set, const QString& mode, const LocalTest& test);

    Q_INVOKABLE void stop();
    Q_INVOKABLE void setPaused(bool p);
    Q_INVOKABLE void restart();

    bool running() const { return running_; }
    bool paused() const { return paused_.load(); }
    QString set() const { return set_; }
    QString mode() const { return mode_; }
    bool linkActive() const { return link_ != 0 && running_; }
    QString linkNames() const { return linkNames_; }
    bool watching() const { return link_ != 0 && linkWatch_; }
    int catchUp() const { return catchUp_; }
    QString error() const { return error_; }
    QString netStatus() const { return netStatus_; }
    int netPing() const { return netPing_; }
    int netRollback() const { return netRollback_; }
    FrameBox* frames() { return &frames_; }

signals:
    void stateChanged();
    void errorChanged();
    void netChanged();
    void frameReady();
    // the game thread stopped by itself (an error, the other player left)
    void ended(const QString& reason);
    // a better picture of a game's attract mode was kept for its card
    void artChanged(const QString& set);
    // an online match's game: a status line for its GameProcess (link: playLink's number)
    void linkStatus(const QString& line, quint64 link);
    // an online match's game started (its screen comes up), or went back to the menus after its end
    void linkStarted(const QString& set);
    void linkParked();
    // a lobby match's game wrote packets for its spectators (each after its u16 length), for its GameProcess's feed
    void linkFeed(const QByteArray& packets, quint64 link);

private:
    void launch(const QString& set, const QString& mode, std::shared_ptr<NetConfig> net);
    void run(QString set, QString mode, std::shared_ptr<NetConfig> net, quint64 generation,
             std::shared_ptr<LocalTest> localTest);
    void post(std::function<void()> f);
    void fail(quint64 generation, const QString& why);
    void onLinkLine(quint64 generation, const QString& line);
    void onLinkDone(quint64 generation, bool byItself);

    InputHub* input_;
    FrameBox frames_;
    std::thread worker_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> paused_{false};
    std::atomic<bool> restart_{false};
    std::atomic<bool> park_{false};  // the running online match is to stop once its end has played
    std::atomic<quint64> generation_{0};
    bool running_ = false;
    QString set_, mode_, error_;
    QString netStatus_;
    int netPing_ = 0, netRollback_ = 0;
    int catchUp_ = -1;
    std::shared_ptr<NetConfig> lastNet_;
    // the online match (its generation; 0 none), and how it stands
    quint64 link_ = 0;
    QString linkMatch_, linkMode_, linkNames_;
    bool linkResult_ = false;  // its result went out
    bool linkEnded_ = false;   // its game stopped by itself (desync, disconnected, error, the peer gone after a result)
    bool linkWatch_ = false;   // it is a match this player watches
    std::shared_ptr<feed::WatchFeed> watchFeed_;  // its feeds, while watching
    QString autoplay_, hashLog_;
    std::atomic<int> runAhead_{0};
    std::shared_ptr<LocalTest> localTest_;  // --runahead-test: the next local game's script (taken by launch)
};
