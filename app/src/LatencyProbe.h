#pragma once
// --latency-test: how long a press on a controller takes to reach the screen, and where that time goes.
//
// One of SDL's virtual controllers stands in for player 1's (the PC's own are left out) and is pressed at known
// moments by a script on its own thread: START, then directions on the fighter select, then HIGH PUNCH, DOWN (crouch)
// and RIGHT (a step) in the fight.
// Along the way each step says when it happened, on one clock (QueryPerformanceCounter):
//   - the press itself (t0), and when the controllers' poll first gave it to the games (seen);
//   - GameSession: when each frame read the controllers (read) and when it was done and handed over (done);
//   - which frame first answered the press: the frames from the press on are played again without it, from the state
//     saved just before them, and the first whose picture differs is the game's answer (its own lag, which the arcade
//     code decides: the app cannot change it);
//   - GameView: when the renderer took that frame (sync); the game's window: when it presented it (swap);
//   - the screen: a marker in the picture's corner carries the frame's number as a colour, read back from the desktop
//     by DXGI Desktop Duplication, which says when the desktop image that shows it was presented (screen).
// It prints each press and the medians, and writes them to a CSV.
#include <QColor>
#include <QMutex>
#include <QString>

#include <atomic>
#include <cstdint>
#include <functional>
#include <thread>
#include <vector>

class EmuCore;
class QQuickItem;
class QQuickWindow;
struct SDL_Joystick;

class LatencyProbe {
public:
    struct Options {
        QString set = QStringLiteral("umk3");
        QString out;        // the CSV (and a .txt beside it with what was printed)
        int presses = 10;   // per phase
        int holdMs = 100;   // how long each press is held
    };

    // the running test's probe, else null
    static LatencyProbe* instance();
    // before SDL's gamepads start (InputHub): only virtual controllers are seen
    static LatencyProbe* create(const Options& options);
    ~LatencyProbe();

    // GUI thread. The virtual controller, once SDL's gamepads are up (it becomes player 1's)
    bool attachPad();
    // the game's window and its picture (GameView); start runs the script, and at its end finished(exit code) is
    // called on the GUI thread
    void watch(QQuickWindow* window, QQuickItem* view);
    void start();
    std::function<void(int)> finished;

    // InputHub: what it gives player 1's game now
    void padsSeen(uint16_t p1);
    // game thread, local play: the controllers as given to the core for this frame (before it runs), and the frame
    // done and handed over as `serial` (FrameBox's); step(p1, p2) plays a frame again as the session's tick does (the
    // select screen's clock held, run-ahead), leaving the picture it would show in the core's
    void setFrameRate(double fps) { fps_ = fps; }
    void beforeFrame(EmuCore& core, uint64_t frame, uint16_t p1, uint16_t p2);
    void afterFrame(EmuCore& core, uint64_t frame, quint64 serial, const std::function<void(uint16_t, uint16_t)>& step);
    // render thread: this window's picture carries the marker; the frame the renderer took; the window presented
    bool marks(const QQuickWindow* window) const { return window && window == window_; }
    void synced(quint64 serial);
    void swapped();
    static QColor markColor(quint64 serial);
    static constexpr int kMarkSize = 16;  // the marker's side, in the picture's units

    static int64_t now();

private:
    explicit LatencyProbe(const Options& options);
    struct Press {
        QString phase;
        int button = 0;     // SDL's gamepad button
        uint16_t bit = 0;   // what it is in the games (pad::)
        bool measured = true;
        int64_t t0 = 0, seen = 0, read = 0, done = 0;
        int64_t frameN = -1, frameE = -1;
        quint64 serialE = 0;
    };
    struct Shown {
        quint64 serial;
        int64_t t;
    };
    void script();
    void press(Press p);
    void sleepMs(int ms);
    void duplicate();
    void report();

    Options opt_;
    SDL_Joystick* joy_ = nullptr;
    unsigned joyId_ = 0;
    QQuickWindow* window_ = nullptr;
    int markX_ = 0, markY_ = 0;  // the marker's middle on the desktop, physical pixels
    double fps_ = 54.7;
    double refreshHz_ = 0;
    std::thread script_, dup_;
    std::atomic<bool> stop_{false};

    mutable QMutex m_;
    std::vector<Press> presses_;
    int pending_ = -1;  // the press waiting to be read by a frame
    struct Frame {
        uint64_t frame;
        int64_t read, done;
        quint64 serial;
    };
    std::vector<Frame> frames_;
    std::vector<Shown> synced_, swapped_, screen_;
    std::atomic<quint64> lastSynced_{0};
    quint64 lastSwapped_ = 0;
    QString dupNote_;

    // game thread: the frames after a press, kept until they can be played again without it
    struct Capture {
        int press = -1;
        uint64_t n = 0;
        uint16_t bit = 0;
        std::vector<uint8_t> state;
        std::vector<uint32_t> hash;
        std::vector<std::pair<uint16_t, uint16_t>> pads;
    } cap_;
    uint16_t prevP1_ = 0;
};
