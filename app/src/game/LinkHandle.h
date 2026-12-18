#pragma once
// The game's process (UltimateArcadeGame.exe): one online match conversation the launcher's MatchController holds
// with it, through a GameProcess there (online/GameProcess.h) and the pipe (GamePipe.h). A match's `start` line goes
// to GameSession::playLink, and its status lines go back in the protocol's words (mk3d-rollback docs/PROTOCOL.md
// section 3), so MatchController drives it as it drives an MK3D game process. Its hold point is "ready": no match of
// it runs. A lobby match's spectator feed (docs/PROTOCOL.md 1.10.1) goes between this process's game and the
// launcher's FeedLink over loopback TCP, as an MK3D game process's does (start's feed=): a player's game writes its
// packets there (GameSession::linkFeed), a spectator's reads both players' from there (GameSession::watchFeed).
#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

class GameSession;
class QTcpSocket;

class LinkHandle : public QObject {
    Q_OBJECT
public:
    LinkHandle(GameSession* session, const QString& gameId, const QString& sessionDir, QObject* parent = nullptr);
    ~LinkHandle() override;

    // "boots" to the hold point: booting, then ready
    void start();
    void quit();  // a match it plays closes; then it is gone
    QString status() const { return status_; }
    QString state() const { return status_.section(QLatin1Char(' '), 0, 0); }
    bool isReady() const { return state() == QLatin1String("ready"); }
    // start, park, quit
    void command(const QString& line);

signals:
    void statusChanged(const QString& line);
    void gone();  // its game ended (a quit, or the player left the match): the launcher's GameProcess has "exited"

private:
    void setStatus(const QString& line);
    void onSessionStatus(const QString& line, quint64 link);
    void exitLater();
    // the feed's connection to FeedLink: a player's writes (everything again after a reconnection: a spectator's game
    // takes repeats), a spectator's reads and hands whole packets to the game
    void openFeed(const QString& endpoint, bool watch, quint64 link);
    void connectFeed();
    void closeFeed(bool graceful);
    void onLinkFeed(const QByteArray& packets, quint64 link);
    void onFeedReadable();

    QPointer<GameSession> session_;
    QString gameId_;
    QString sessionDir_;
    QString status_;
    bool running_ = false;
    quint64 link_ = 0;  // GameSession's number for the match this one started (0: none)
    QString linkMatch_;  // and its id
    QPointer<QTcpSocket> feed_;
    QString feedHost_;
    quint16 feedPort_ = 0;
    bool feedWatch_ = false;
    quint64 feedLink_ = 0;  // the match whose feed it carries (it outlives link_ by its last packets)
    QByteArray feedAll_;    // a player's: everything its game wrote for this match
    QByteArray feedIn_;     // a spectator's: the start of a packet still coming
    QTimer feedRetry_;
};
