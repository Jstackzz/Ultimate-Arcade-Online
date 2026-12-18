#pragma once
// The launcher's side of the game's own process. Every game is played in UltimateArcadeGame.exe, a program of its own
// beside UltimateArcade.exe: its own taskbar entry and window, so a stream (OBS's Window or Game Capture) can take the
// game alone. GameHost starts it when a game is wanted (a mode chosen here, or an online match's GameProcess), talks
// to it over a local socket (GamePipe.h, docs/GAME-PROCESS.md) and ends it once nothing wants it. The game reads its
// own controllers and keys; the launcher sends it what to play, the online state its screens show (the search, a
// match found, a rating) and the settings it changed. If the game's process crashes the launcher stays up and says so.
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

class GamePipe;
class GameProcess;
class OnlineHub;
class QLocalServer;
class Settings;

class GameHost : public QObject {
    Q_OBJECT
    // the game's window is up (or on its way: from the moment a game is chosen)
    Q_PROPERTY(bool open READ open NOTIFY windowChanged)
    Q_PROPERTY(QString set READ set NOTIFY windowChanged)
    // arcade, versus, training, net (Direct Connect), link (a server match), after (between the matches of a series: its
    // screen, no game in the window)
    Q_PROPERTY(QString mode READ mode NOTIFY windowChanged)
    Q_PROPERTY(bool local READ local NOTIFY windowChanged)   // a local game: it pauses when its window is left
    Q_PROPERTY(bool active READ active NOTIFY windowChanged) // the game's window is the one the player is in

public:
    explicit GameHost(Settings* settings, QObject* parent = nullptr);
    ~GameHost() override;
    static GameHost* instance();

    // its search and match state goes to the game's screens (the search banner, MATCH FOUND, a rating), and what
    // the player chooses there comes back to it
    void setOnline(OnlineHub* hub);
    // more of the game's command line (tests: no window, autoplay, a window size; the launcher's overrides)
    void setGameArgs(const QStringList& args) { gameArgs_ = args; }
    QString program() const;

    Q_INVOKABLE void play(const QString& set, const QString& mode);
    Q_INVOKABLE void playNet(const QString& set, int side, int port, const QString& peer, int delay);
    Q_INVOKABLE void bringForward();
    // the game ends: a local one quits to the menu, an online one leaves its match
    Q_INVOKABLE void close();
    // the game's process ends now and is waited for (the app quitting, an update installing)
    void shutdown(int waitMs = 4000);

    bool open() const { return open_; }
    QString set() const { return set_; }
    QString mode() const { return mode_; }
    bool local() const {
        return open_ && mode_ != QLatin1String("link") && mode_ != QLatin1String("net") && mode_ != QLatin1String("after");
    }
    bool active() const { return active_; }
    qint64 pid() const;
    bool running() const { return proc_ && proc_->state() != QProcess::NotRunning; }

    // GameProcess: a match conversation with the game's process (its number), its lines, its end
    int openHandle(GameProcess* p, const QString& gameId, const QString& sessionDir, QString* error);
    void command(int handle, const QString& line);
    void dropHandle(int handle);

    // a message as it is (tests: the --shot harness's steps for the game's window, its pictures)
    void send(const QJsonObject& message);
    // tests: stops the game's GameSession (as its pause menu's LEAVE MATCH ends the game)
    void stopGame();

signals:
    void windowChanged();
    void closed();  // the game's window went away: the game is over
    void linkStarted(const QString& set);
    void linkParked();
    void crashed(const QString& why);
    void message(const QJsonObject& m);  // every message from the game (tests)

private:
    bool ensureProcess(QString* error);
    void onMessage(const QJsonObject& m);
    void onFinished(int exitCode, QProcess::ExitStatus status);
    void quitWhenIdle();
    void allowForeground();
    void sendOnline();
    void setWindow(bool open, const QString& set, const QString& mode, bool active);

    Settings* settings_;
    QPointer<OnlineHub> online_;
    QStringList gameArgs_;
    QLocalServer* server_ = nullptr;
    QString serverName_;
    QPointer<QProcess> proc_;
    QPointer<GamePipe> pipe_;
    void* job_ = nullptr;   // the game's process ends with the launcher's (a job object)
    bool quitting_ = false;  // a quit was sent: its end is no crash
    QList<QJsonObject> waiting_;  // sent before the game connected
    QHash<int, QPointer<GameProcess>> handles_;
    int nextHandle_ = 1;
    bool open_ = false, active_ = false;
    QString set_, mode_;
    bool fromGame_ = false;  // a setting being written for the game: not sent back to it
    QTimer onlineTimer_;
    QJsonObject lastOnline_;
    QTimer idleTimer_;
};
