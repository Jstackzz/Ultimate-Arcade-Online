#pragma once
// Tournaments of 8 or 16 (docs/PROTOCOL.md 1.15 of the MK3D server), as the menus see them (QML's online.tournaments):
// the open ones of a game, the one this player is in (its bracket, players, chat), and what the player may do in it.
// The bracket is the server's own: it draws it, counts the ready times down, starts each match as a lobby match (no
// accept: MatchController plays it) and moves the winner on; a player who is not ready in time, or leaves, forfeits.
// The rules here follow the MK3D launcher's MenuBridgeTournament.cpp.
#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

class ServerClient;
class MatchController;

class TournamentHub : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)  // the server has tournaments
    // the open tournaments of listGame ({id, name, host, game, size, players, double, rounds, locked, state}), as the
    // server's last list had them
    Q_PROPERTY(QVariantList list READ list NOTIFY listChanged)
    Q_PROPERTY(QString listGame READ listGame NOTIFY listChanged)
    // the tournament this player is in ({} none): the server's state, with the times as the moment they run out
    Q_PROPERTY(QVariantMap current READ current NOTIFY currentChanged)
    Q_PROPERTY(bool inTournament READ inTournament NOTIFY currentChanged)
    Q_PROPERTY(QVariantMap me READ me NOTIFY currentChanged)           // this player's member entry
    Q_PROPERTY(QVariantMap myMatch READ myMatch NOTIFY currentChanged)  // their bracket match to play or being played
    // the bracket in columns: [{name, bracket ("W", "L", "F"), matches: [{id, a, b, aText, bText, state, how, winner,
    // scoreA, scoreB, mine, hidden, readyA, readyB, readyUntil, startsUntil, live}]}], in the server's order
    Q_PROPERTY(QVariantList rounds READ rounds NOTIFY currentChanged)
    Q_PROPERTY(QVariantList players READ players NOTIFY currentChanged)  // [{name, status, color, ping, title, me, place}]
    Q_PROPERTY(QVariantList results READ results NOTIFY currentChanged) // [{place, name, me}] once it is over
    Q_PROPERTY(QString champion READ champion NOTIFY currentChanged)
    Q_PROPERTY(QVariantList chat READ chat NOTIFY chatChanged)           // [{from, text}], "" from: the tournament's own
    Q_PROPERTY(QString password READ password NOTIFY currentChanged)    // a private one's, to its creator
    Q_PROPERTY(bool isHost READ isHost NOTIFY currentChanged)
    // what to say about it now, and what the player may do
    Q_PROPERTY(QString statusText READ statusText NOTIFY tick)
    Q_PROPERTY(bool canReady READ canReady NOTIFY tick)      // their match is to be started: READY is possible
    Q_PROPERTY(bool matchReady READ matchReady NOTIFY tick)  // ... and they have said they are ready
    Q_PROPERTY(bool canStart READ canStart NOTIFY currentChanged)
    Q_PROPERTY(QVariantList playingMatches READ playingMatches NOTIFY currentChanged)  // matches being played, to watch
    Q_PROPERTY(int ticks READ ticks NOTIFY tick)  // changes every second: bindings on the countdowns use it

public:
    TournamentHub(ServerClient* server, MatchController* match, QObject* parent = nullptr);

    bool available() const;
    QVariantList list() const { return list_; }
    QString listGame() const { return listGame_; }
    QVariantMap current() const { return current_; }
    bool inTournament() const { return !current_.isEmpty(); }
    QVariantMap me() const;
    QVariantMap myMatch() const;
    QVariantList rounds() const { return rounds_; }
    QVariantList players() const { return players_; }
    QVariantList results() const;
    QString champion() const;
    QVariantList chat() const { return chat_; }
    QString password() const;
    bool isHost() const;
    QString statusText() const;
    bool canReady() const;
    bool matchReady() const;
    bool canStart() const;
    QVariantList playingMatches() const;
    int ticks() const { return ticks_; }

    // the open tournaments of a game (asked again every few seconds while a screen shows them)
    Q_INVOKABLE void refresh(const QString& game);
    Q_INVOKABLE int openCount(const QString& game) const;  // open ones of that game in the last list
    // size 8 or 16; a private one gets a password made up here (password(), shown to its creator)
    Q_INVOKABLE void create(const QString& game, int size, bool doubleElimination, bool isPrivate);
    Q_INVOKABLE void join(const QString& code, const QString& password = QString());
    Q_INVOKABLE void quick(const QString& game);
    Q_INVOKABLE void setReady(bool ready);
    Q_INVOKABLE void start();    // the host, with 4 or more players
    Q_INVOKABLE void shuffle();  // the host, while it is open
    Q_INVOKABLE void say(const QString& text);
    Q_INVOKABLE void leave();
    // Watching a bracket match that is being played. The one place spectating plugs in: it is a stub until then.
    Q_INVOKABLE void watchMatch(const QString& node);
    Q_INVOKABLE int secondsLeft(double until) const;  // whole seconds to a time in ms since epoch (0 if past)

    // a place of a tournament's players' sentence: "1st", "2nd"...
    static QString placeText(int n);
    Q_INVOKABLE QString placeLabel(int n) const { return placeText(n).toUpper(); }

    // This player cannot start a tournament now (a lobby, a search...): why, or empty. Set by OnlineHub.
    void setBusyCheck(std::function<QString()> check) { busy_ = std::move(check); }
    // The connection or sign-in went: the place is kept by the server for a minute, and sent again at the next login
    void reset();
    // an incoming server message of the tournaments' (true: it was one, and is dealt with)
    bool handleMessage(const QJsonObject& msg);

    // --online-test: tour=host|join|quick, size=, double=, start=<players>, codefile=, expect_place=
    struct Test {
        bool on = false;
        QString role, game, codeFile;
        int size = 8, startAt = 0, expectPlace = 0;
        bool isDouble = false;
        bool watch = false;  // tourwatch=1: with no match of its own, it watches one being played
    };
    void setTest(const Test& test) { test_ = test; }
    void setTestGame(const QString& game) { test_.game = game; }
    bool testOn() const { return test_.on; }
    bool testSignedIn();  // signed in under a test: starts its role; true when it is a tournament test

signals:
    void availableChanged();
    void listChanged();
    void currentChanged();
    void chatChanged();
    void tick();
    // WATCH on a bracket match: OnlineHub::watchMatch loads the tournament's game and asks the server for its feed
    void watchRequested(const QString& game, const QString& node);
    // READY while this player watches another bracket match: OnlineHub::stopWatching ends that watch first
    void stopWatchRequested();
    void notice(const QString& text);                     // a toast
    void testFinished(bool ok, const QString& why);

private:
    void send(QJsonObject msg);
    QJsonObject connection(QJsonObject msg) const;  // the link and ping a join, create and ready carry
    QString busyWhy() const;
    void adopt(const QJsonObject& t);
    void forget();
    void addChat(const QJsonObject& c);
    void rebuild();
    qint64 untilOf(const QJsonValue& seconds) const;  // when a count the state carried runs out (ms since epoch), 0 none
    void announceChanges(const QJsonObject& before);
    void testStep();
    void testFail(const QString& why);

    ServerClient* server_;
    MatchController* match_;
    std::function<QString()> busy_;
    QTimer clock_;
    QVariantList list_;
    QString listGame_;
    QVariantMap current_;
    QJsonObject json_;  // the same, as the server sent it
    qint64 currentAt_ = 0;  // when the state came
    QString pendingPassword_, password_;
    QVariantList rounds_, players_, chat_;
    int ticks_ = 0;
    Test test_;
    bool testDone_ = false, testTried_ = false, testStarted_ = false, testShared_ = false;
    qint64 testReadyAt_ = 0;
    bool readyWhenFree_ = false;  // READY came while watching: it goes once the game is free again
    int testWatchTries_ = 0;      // tourwatch=1: watches asked for, and when the next may be
    qint64 testWatchRetryAt_ = 0;
    QString lastResultText_;
};
