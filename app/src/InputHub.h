#pragma once
// Controllers (SDL3) and the keyboard (through QML), for two jobs: steering the menus (nav signals, with key repeat
// on held directions) and playing (each player's arcade pad as bits, read by the game thread every frame). What the
// buttons do in the games is each player's own (Settings, CONTROLS: Controls.h); the menus' buttons stay as they are.
#include "Controls.h"

#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVariantList>

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

struct SDL_Gamepad;

class InputHub : public QObject {
    Q_OBJECT
    Q_PROPERTY(int padCount READ padCount NOTIFY padsChanged)
    Q_PROPERTY(QStringList padNames READ padNames NOTIFY padsChanged)
    Q_PROPERTY(bool gameMode READ gameMode WRITE setGameMode NOTIFY gameModeChanged)
    Q_PROPERTY(QString glyphs READ glyphs NOTIFY padsChanged)  // "xbox", "playstation", "switch" or "keyboard"
    // per player, per action: {name, pad: its controller inputs, keys: its keys}, labelled as that player's controller
    // and the keyboard label them
    Q_PROPERTY(QVariantList bindings READ bindings NOTIFY bindingsChanged)
    Q_PROPERTY(bool listening READ listening NOTIFY listeningChanged)
    Q_PROPERTY(QString listenNote READ listenNote NOTIFY listeningChanged)  // why the last press was not taken
    Q_PROPERTY(int listenMs READ listenMs CONSTANT)
    // whether this app's window has the controllers at all (the launcher and the game are two processes, both seeing
    // every controller: each is told when they are its own). Off: nothing a controller does reaches this app, neither
    // the menus nor a game; the keyboard follows the window's focus by itself
    Q_PROPERTY(bool controllersOn READ controllersOn WRITE setControllersOn NOTIFY controllersOnChanged)
    // the controllers only while this program's window is the one in front (with controllersOn): the launcher while a
    // game is open, a local game's window
    Q_PROPERTY(bool inFrontOnly READ inFrontOnly WRITE setInFrontOnly NOTIFY inFrontOnlyChanged)

public:
    explicit InputHub(QObject* parent = nullptr);
    ~InputHub() override;

    // a key from QML; true when it was taken (menus: navigation, game: a pad button or pause)
    Q_INVOKABLE bool keyEvent(int key, bool pressed, bool autoRepeat);
    // a short rumble on player's controller (0 or 1)
    Q_INVOKABLE void rumble(int player, int ms);
    // while a "back" nav is handled: true when it is the keyboard repeating a key that is still held (not a new press)
    Q_INVOKABLE bool backRepeat() const { return backRepeat_; }
    // is any button or key still down now (the sticks, the d-pad and the arrow keys left out: a worn stick that never rests
    // must not hold a screen up for good)? A card that asks a question (OPPONENT FOUND, an invite) takes no answer while
    // something that was pressed before it came up is still held. Unlike gameMode's keys, the keys counted here are
    // not forgotten when the game's input mode changes
    Q_INVOKABLE bool anyHeld();

    // Settings, CONTROLS: the next press on player's controller (player 2's with one controller: that one) or, for
    // player 1, a key goes to action (controls::Action), in place of what it had; an action that had that button or
    // key takes the old one (a swap). The menus' buttons are silent meanwhile; Back, B (a tap; held for a moment it
    // is the press) and Esc cancel, as do 5 s without a press. False when there is nothing to press (player 2's
    // controller), with listenNote saying so. listened() says how it ended.
    Q_INVOKABLE bool listen(int player, int action);
    Q_INVOKABLE void stopListening();
    // the player's controls as they first were
    Q_INVOKABLE void resetBindings(int player);
    // the controls read again from Settings (the game's process: the launcher changed them)
    void reloadControls();

    // read by the game thread: a player's arcade pad, pad:: bits
    uint16_t padState(int player) const { return player >= 0 && player < 2 ? pads_[player].load() : 0; }
    // the game thread, right before a frame: the controllers read now (SDL's state brought up to date on this
    // thread), so a press reaches the frame without waiting for the window's thread to poll
    void refreshPads();
    // the keys held go (the window lost the focus: their releases will not come to it)
    Q_INVOKABLE void clearKeys();
    bool controllersOn() const { return controllersOn_.load(); }
    void setControllersOn(bool on);
    bool inFrontOnly() const { return inFrontOnly_.load(); }
    void setInFrontOnly(bool on);

    int padCount() const { return int(open_.size()); }
    QStringList padNames() const;
    bool gameMode() const { return gameMode_; }
    void setGameMode(bool on);
    QString glyphs() const;
    QVariantList bindings() const;
    bool listening() const { return listen_.active; }
    QString listenNote() const { return listen_.note; }
    int listenMs() const { return kListenMs; }

signals:
    // up, down, left, right, accept, back, option (Y / Tab), tabLeft, tabRight, start
    void nav(const QString& action);
    // a menu button let go (the keyboard's or a pad's B / back only: holding it is how a match found is declined)
    void navReleased(const QString& action);
    void pauseRequested();  // in a game: BACK / VIEW on a controller, Escape on the keyboard
    void padsChanged();
    void gameModeChanged();
    void controllersOnChanged();
    void inFrontOnlyChanged();
    void bindingsChanged();
    void listeningChanged();
    // listening is over: what came of it, for a toast ("HIGH PUNCH: RB (swapped with RUN)"); empty when cancelled
    void listened(const QString& result);

private:
    static constexpr int kListenMs = 5000;
    void poll();
    void openPad(uint32_t id);
    void closePad(uint32_t id);
    void navPress(const QString& action);
    void updatePads();
    void makePads();  // under padLock_
    uint16_t keyBits(int key) const;
    // listening
    int padIndex(uint32_t id) const;
    int listenPad(int player) const;
    SDL_Gamepad* labelPad(int player) const;
    void saveControls(int player);
    void heardButton(int index, int button, bool down);
    void heardPad(int input);
    void heardKey(int key);
    void pollListening();
    void endListening(const QString& result);
    void note(const QString& why);

    struct Pad {
        uint32_t id = 0;
        SDL_Gamepad* pad = nullptr;
        QString name;
        int type = 0;
        uint16_t triggerHeld = 0;              // the actions its triggers hold down, pad:: bits (PadBits)
        bool triggerDown[2] = {false, false};  // each trigger as a button, for listening
    };
    std::vector<Pad> open_;
    // open_, controls_, the trigger and latch state and keyboard_: the window's thread and the game thread's
    // refreshPads both make the pads from them
    mutable std::mutex padLock_;
    std::atomic<bool> controllersOn_{true};
    std::atomic<bool> inFrontOnly_{false};
    bool padsHere() const;  // the controllers are this program's now
    bool padsWereHere_ = false;  // at the last makePads (under padLock_)
    std::atomic<bool> gameModeOn_{false};  // gameMode_, for the game thread
    QTimer timer_;
    bool ok_ = false;
    bool gameMode_ = false;
    bool backDown_ = false, backRepeat_ = false;
    qint64 backAt_ = 0;  // when "back" last came (a release that never came does not make every press a repeat)
    std::atomic<uint16_t> keyboard_{0};  // player 1's keys
    QList<int> keysDown_;    // the keys held down in a game, for keyboard_
    QSet<int> heldKeys_;     // every key held, in menus and in games alike (anyHeld)
    std::array<std::atomic<uint16_t>, 2> pads_{};
    uint16_t latched_[2] = {0, 0};  // buttons held as the game took the controllers: not the game's until let go
    controls::Player controls_[2];

    struct Listen {
        bool active = false;
        int player = 0, action = 0;
        qint64 until = 0;
        qint64 eastAt = 0;  // B went down (when) and may be a press
        int eastPad = -1;
        QString note;
    } listen_;

    // held directions repeat in menus
    QString heldNav_;
    qint64 heldSince_ = 0, lastRepeat_ = 0;
    int stickDir_[2] = {0, 0};  // left stick of the first controller, as a menu direction (-1, 0, 1 per axis)
};
