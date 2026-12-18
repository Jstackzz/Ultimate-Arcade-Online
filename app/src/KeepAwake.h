#pragma once
// Keeps the PC and its screen awake while a game runs or the online client is busy (HANDOFF P11): no screen saver,
// no display going dark, no sleep in the middle of a fight or of a search that finds a match a few minutes on.
//
// One place drives it, the launcher's main thread: Windows keeps a thread's request (SetThreadExecutionState) until
// that thread changes it, and the launcher outlives every game. "A game runs" is the game's window, in its own process
// (GameHost: a local game, Direct Connect, a server's match or a match watched); "busy" is any online phase but idle
// (a search, a match found, connecting, played, its result, a match watched). The previews behind the menus (the
// launcher's own attract mode) do not count, and the game's process never asks for itself. It lets go 2 s after the
// last reason went (a game's window opening goes closed and open again in a moment; the next game may follow at once).
#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>

class KeepAwake : public QObject {
    Q_OBJECT
public:
    // why: what holds the PC awake now ("" when nothing does), asked again on update()
    explicit KeepAwake(std::function<QString()> why, QObject* parent = nullptr);
    ~KeepAwake() override;

    bool on() const { return on_; }
    QString reason() const { return reason_; }
    void update();

private:
    void set(bool on, const QString& why);

    std::function<QString()> why_;
    QTimer offLater_;
    bool on_ = false;
    QString reason_;
};
