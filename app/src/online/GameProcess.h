#pragma once
// MK3D's launcher runs each game as a process and talks to it through cmd.txt and status.txt (mk3d-rollback
// docs/PROTOCOL.md section 3). Here the games run in the game's own process (UltimateArcadeGame.exe, GameHost.h),
// one for every game, and GameProcess is one match conversation with it: its start, park and quit lines go there
// through the pipe (GamePipe.h), where a LinkHandle (game/LinkHandle.h) plays them on the game's GameSession, and its
// status lines come back in the protocol's words, so MatchController drives it as it drives an MK3D game process. The
// game's process starts when the first of these (or a local game) wants it and ends when none does; a crash of it is
// this one's "exited" with crashed set. A lobby match's spectator feed goes between that process's game and the
// launcher's FeedLink over loopback TCP, as an MK3D game process's does (start's feed=).
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>

class GameProcess : public QObject {
    Q_OBJECT
public:
    GameProcess(const QString& gameId, int instance, QObject* parent = nullptr);
    ~GameProcess() override;

    // "boots" to the hold point: booting (the game's process starting, if it was not), then ready
    bool start(const QString& exe, QString* error, bool netMode = true);
    void setEnv(const QString&, const QString&) {}
    void setArgs(const QStringList&) {}
    void quit();  // a match it plays closes; then it has "exited"
    void kill() { quit(); }
    bool isRunning() const { return running_; }
    qint64 pid() const;  // the game's process while running (WinUtil.h freezes nothing)

    QString gameId() const { return gameId_; }
    int instance() const { return instance_; }
    QString sessionDir() const { return sessionDir_; }
    QString status() const { return status_; }
    int exitCode() const { return exitCode_; }
    QString state() const { return status_.section(QLatin1Char(' '), 0, 0); }
    bool isReady() const { return state() == QLatin1String("ready"); }

    // start, park, quit (rematch is not used: every match starts from the hold point)
    void command(const QString& line);
    bool commandWaiting() const { return false; }

    static QHash<QString, QString> parseKeys(const QString& line);  // key=value tokens after the verb
    static bool codeStale(const QString&) { return false; }

    // GameHost: a status line from its LinkHandle; its game is gone (a quit, the player left); the process ended
    void onStatus(const QString& line);
    void onGone();
    void onProcessEnded(int exitCode, bool crashed);

signals:
    void statusChanged(const QString& line);
    void outputLine(const QString& line);
    void exited(int exitCode, bool crashed);

private:
    // the status as a game process would write it: read on the launcher's next poll, so never inside command()
    void setStatus(const QString& line);
    void exitLater(int code, bool crashed);

    QString gameId_;
    int instance_;
    int handle_ = 0;  // its number with GameHost (0: none)
    QString sessionDir_;
    QString status_;
    bool running_ = false;
    int exitCode_ = 0;
};
