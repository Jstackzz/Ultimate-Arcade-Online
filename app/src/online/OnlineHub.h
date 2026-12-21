#pragma once
// What the menus see of online play (QML's "online"): the connection to the MK3D server on Oracle Cloud and the
// account, Ranked and Kasual searches with their series, lobbies, the leaderboard and profiles. MK3D's ServerClient and
// MatchController do the work; this turns their messages into properties.
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

class ServerClient;
class MatchController;
class TournamentHub;

class OnlineHub : public QObject {
    Q_OBJECT
    // the connection: "offline", "connecting", "online" (not signed in) or "signedIn"
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString account READ account NOTIFY changed)
    Q_PROPERTY(QString lastName READ lastName NOTIFY changed)  // the name signed in with last
    Q_PROPERTY(bool remembered READ remembered NOTIFY changed)  // a sign-in to resume
    // the server turned the saved sign-in down for good (bad_token): the sign-in screen says so
    Q_PROPERTY(bool signInLost READ signInLost NOTIFY changed)
    // this account signed in somewhere else, which took the connection: this PC waits (ONLINE signs in here again)
    Q_PROPERTY(bool signedInElsewhere READ signedInElsewhere NOTIFY changed)
    // this PC never signed in (no sign-in remembered, no name saved): the first PRESS START asks for an account
    Q_PROPERTY(bool newHere READ newHere NOTIFY changed)
    Q_PROPERTY(bool waiting READ waiting NOTIFY changed)        // a sign-in on its way
    Q_PROPERTY(QString error READ error NOTIFY changed)         // the last thing that went wrong, for the screen showing it
    Q_PROPERTY(QString motd READ motd NOTIFY changed)
    Q_PROPERTY(int onlineCount READ onlineCount NOTIFY countsChanged)
    Q_PROPERTY(QVariantMap gameCounts READ gameCounts NOTIFY countsChanged)  // per game: playing, searching, matches, lobbies
    // matchmaking: MatchController's phase in lower case (idle, searching, found, connecting, starting, playing,
    // reporting, finishing), the search, the match found and its countdown, the series and the last result
    Q_PROPERTY(QString phase READ phase NOTIFY matchChanged)
    Q_PROPERTY(QString phaseText READ phaseText NOTIFY matchChanged)
    Q_PROPERTY(QString searchGame READ searchGame NOTIFY matchChanged)
    Q_PROPERTY(bool searchRanked READ searchRanked NOTIFY matchChanged)
    Q_PROPERTY(int searchSeconds READ searchSeconds NOTIFY tick)
    Q_PROPERTY(QVariantMap found READ found NOTIFY matchChanged)
    Q_PROPERTY(int acceptSeconds READ acceptSeconds NOTIFY tick)
    // the queue match now on was accepted by the launcher itself (Settings, Accept matches automatically)
    Q_PROPERTY(bool autoAccepted READ autoAccepted NOTIFY matchChanged)
    // the accept screen's stage (OpponentFound.qml): "" nothing to show (also for a series' next match, a lobby's and
    // a tournament's, which are not asked about), found (ACCEPT / DECLINE), accepted (waiting for the other),
    // connecting (both accepted), starting
    Q_PROPERTY(QString matchStage READ matchStage NOTIFY matchChanged)
    Q_PROPERTY(QVariantMap series READ series NOTIFY matchChanged)
    Q_PROPERTY(int seriesSeconds READ seriesSeconds NOTIFY tick)
    Q_PROPERTY(QVariantMap result READ result NOTIFY matchChanged)
    // lobbies: the list, and the one this player is in ({} none)
    Q_PROPERTY(QVariantList lobbies READ lobbies NOTIFY lobbiesChanged)
    Q_PROPERTY(QVariantMap lobby READ lobby NOTIFY lobbyChanged)
    Q_PROPERTY(bool lobbyReady READ lobbyReady NOTIFY lobbyChanged)
    // spectating (docs/PROTOCOL.md 1.10.1): a lobby match this player's game plays as they watch it (its start
    // included); gameBusy: the game still has a match (played, watched, or its end playing), so Ready waits for it
    Q_PROPERTY(bool willSearchOn READ willSearchOn NOTIFY matchChanged)  // a series is over: the search goes on
    // a search that waits for the sign-in (the connection came back a moment ago, or the saved sign-in is on its way)
    Q_PROPERTY(bool searchWaiting READ searchWaiting NOTIFY matchChanged)
    Q_PROPERTY(bool watching READ watching NOTIFY matchChanged)
    Q_PROPERTY(bool gameBusy READ gameBusy NOTIFY matchChanged)
    // King of the Hill (1.10.2), from the lobby's state: the seconds its two players have left to ready while someone
    // waits in line (-1: no limit), and the rating of the last match's winner this player may give now
    Q_PROPERTY(int readySeconds READ readySeconds NOTIFY tick)
    Q_PROPERTY(bool canRate READ canRate NOTIFY tick)
    Q_PROPERTY(int rateSeconds READ rateSeconds NOTIFY tick)
    // the leaderboard asked for last, and a profile
    Q_PROPERTY(QVariantMap board READ board NOTIFY boardChanged)
    Q_PROPERTY(QVariantMap profile READ profile NOTIFY profileChanged)
    // this player's own profile (the answer to loadProfile() with no name), kept apart as `profile` is also asked for
    // others: {name, stats: {<game>: {kombat: {ranked: {elo, title, wins, losses, next}, casual: {wins, losses},
    // respect: {points, ratings}}}}}. Asked again after each ranked set and each Kasual match.
    Q_PROPERTY(QVariantMap myProfile READ myProfile NOTIFY profileChanged)
    // PLAYERS ONLINE: the room of one game ({game, count, players: [{name, status, title}], elsewhere: {game: n}}) and
    // its chat (the last 50 lines, {from, text, ts}); invites: who the lobby's host can invite, and the invite this
    // player has been sent ({} none: from, title, lobby (its code), name, game, mode, koth)
    Q_PROPERTY(QString playersGame READ playersGame NOTIFY playersChanged)
    Q_PROPERTY(QVariantMap players READ players NOTIFY playersChanged)
    Q_PROPERTY(QVariantList playersChat READ playersChat NOTIFY playersChatChanged)
    Q_PROPERTY(QVariantList invitable READ invitable NOTIFY invitableChanged)
    Q_PROPERTY(QVariantMap invitation READ invitation NOTIFY inviteChanged)
    Q_PROPERTY(int inviteSeconds READ inviteSeconds NOTIFY tick)
    // tournaments of 8 or 16 (TournamentHub.h): the open ones, the one this player is in, its bracket
    Q_PROPERTY(QObject* tournaments READ tournaments CONSTANT)

public:
    explicit OnlineHub(QObject* parent = nullptr);
    ~OnlineHub() override;

    QString state() const;
    QString account() const;
    QString lastName() const;
    bool remembered() const;
    bool newHere() const;
    bool waiting() const { return waiting_; }
    bool signInLost() const { return signInLost_; }
    bool signedInElsewhere() const;
    bool searchWaiting() const { return !pendingGame_.isEmpty(); }
    QString error() const { return error_; }
    QString motd() const;
    int onlineCount() const { return onlineCount_; }
    QVariantMap gameCounts() const { return gameCounts_; }
    QString phase() const;
    QString phaseText() const;
    QString searchGame() const;
    bool searchRanked() const;
    int searchSeconds() const;
    QVariantMap found() const;
    int acceptSeconds() const;
    bool autoAccepted() const;
    QString matchStage() const;
    QVariantMap series() const;
    int seriesSeconds() const;
    QVariantMap result() const { return result_; }
    QVariantList lobbies() const { return lobbies_; }
    QVariantMap lobby() const { return lobby_; }
    bool lobbyReady() const;
    bool watching() const;
    bool gameBusy() const;
    bool willSearchOn() const;
    int readySeconds() const;
    bool canRate() const;
    int rateSeconds() const;
    QVariantMap board() const { return board_; }
    QVariantMap profile() const { return profile_; }
    QVariantMap myProfile() const { return myProfile_; }
    QString playersGame() const { return playersGame_; }
    QVariantMap players() const { return players_; }
    QVariantList playersChat() const { return playersChat_; }
    QVariantList invitable() const { return invitable_; }
    QVariantMap invitation() const { return invitation_; }
    int inviteSeconds() const;

    // the server has this feature (its welcome's list: "players", "invite")
    Q_INVOKABLE bool serverHas(const QString& feature) const;
    Q_INVOKABLE void connectServer();
    Q_INVOKABLE void signIn(const QString& name, const QString& password, bool remember);
    Q_INVOKABLE void createAccount(const QString& name, const QString& password, bool remember);
    Q_INVOKABLE void signOut();
    Q_INVOKABLE void clearError();

    Q_INVOKABLE bool search(const QString& game, bool ranked);
    Q_INVOKABLE void cancelSearch();
    Q_INVOKABLE void accept();
    Q_INVOKABLE void decline();
    // DECLINE on the accept screen: the search goes on (the owner's rule: only CANCEL SEARCH ends it)
    Q_INVOKABLE void declineAndSearchOn();
    Q_INVOKABLE void rematch();      // the series' next match
    // a ranked set left after a match counted is lost. searchOn: the search it came from goes on (LEAVE); false (BACK,
    // out of the screen): nothing searches afterwards
    Q_INVOKABLE void leaveSeries(bool searchOn = true);
    Q_INVOKABLE void clearResult();

    Q_INVOKABLE void refreshLobbies(const QString& game = QString());
    // mode: "kombat" (a versus match) or "sparring" (Online Practice: endless, a friend joins by code); koth: King of
    // the Hill (kombat only), where the winner stays on and whoever waits in line plays them next
    // duel: a private match, one on one (1.10.4): its two players alone, a Kasual series' score from match to match; it
    // stays off the list (openToAll false) and is found by its code or an invite, or is listed for anyone to join
    Q_INVOKABLE void createLobby(const QString& game, const QString& mode, const QString& password, bool koth = false,
                                 bool duel = false, bool openToAll = false);
    // to play (King of the Hill: in line when both places are taken). A plain lobby whose two places were taken
    // meanwhile is joined again to watch, as MK3D's launcher does
    Q_INVOKABLE void joinLobby(const QString& id, const QString& password = QString());
    // to watch: each of its matches plays in this player's game, from the players' start (a match under way too)
    Q_INVOKABLE void watchLobby(const QString& id, const QString& password = QString());
    // a spectator takes a free place to play ("player"; King of the Hill: gets in line), a player steps aside to watch
    // or a King of the Hill line member leaves the line ("spectator")
    Q_INVOKABLE void setRole(const QString& role);
    // a tournament's match under way, by its bracket node (as W1.2), through the server's tournament_watch: it plays
    // in this player's game window as a lobby's does (spectate, then its feed). game: the tournament's game. False,
    // with a notice, when this player's game cannot take it now. The one way in for watching a given live match:
    // TournamentHub::watchMatch(node) calls it; lobbies use watchLobby
    Q_INVOKABLE bool watchMatch(const QString& game, const QString& node);
    // the match being watched goes from this player's game now (back to the menus); a lobby's next one comes again
    // (a tournament's watch ends)
    Q_INVOKABLE void stopWatching();
    // King of the Hill: how the last match's winner played, 0 to 10 (a spectator of it, once, while it is open);
    // -1 lets it go unrated
    Q_INVOKABLE void rate(int score);
    Q_INVOKABLE void leaveLobby();
    Q_INVOKABLE void setReady(bool ready);
    Q_INVOKABLE void chat(const QString& text);
    // the player left a lobby match (its pause menu): not ready for another until they say so. Online Practice keeps
    // both ready after each match, so its next one would count down by itself; the server takes the change only
    // once the match is over, so it goes out then
    Q_INVOKABLE void standDown();

    // by: "elo" (Ranked) or "respect" (the Respect Points King of the Hill spectators gave); the answer says which it is
    Q_INVOKABLE void loadBoard(const QString& game, const QString& by = QStringLiteral("elo"));
    Q_INVOKABLE void loadProfile(const QString& name = QString());

    // presence (docs/PROTOCOL.md 1.14): the game the menus are on (game) and the one the player is in ("" none: the
    // title, the home screen); sent when it changes, and again after each sign-in
    Q_INVOKABLE void setPresence(const QString& game, const QString& playing);
    // PLAYERS ONLINE: open a game's room (its list and chat, live), leave it, say something in it
    Q_INVOKABLE void openPlayers(const QString& game);
    Q_INVOKABLE void closePlayers();
    Q_INVOKABLE void sayToPlayers(const QString& text);
    // lobby invites: the lobby's host asks who can be invited (again for as long as the screen shows it), invites
    // one by name; the invited player answers
    Q_INVOKABLE void refreshInvitable();
    Q_INVOKABLE void invite(const QString& name);
    Q_INVOKABLE void answerInvite(bool accept);

    // tests (--online-test): sign in or create the account, search, accept and rematch by themselves; or, with lobby
    // "host" or "join", make a lobby of mode (kombat, or sparring: Online Practice) or join one (the first of the
    // game, or the code the host writes to codeFile, as a practice room is not listed), get ready and play its matches
    void setTestAccept(bool on) { test_.accept = on; }
    void runTest(const QString& name, const QString& password, const QString& game, bool ranked, int matches,
                 const QString& lobby = QString(), const QString& mode = QStringLiteral("kombat"),
                 const QString& codeFile = QString());

    // more of --online-test: players=<game> (open that game's room: lists who is there), say=<text> (said once
    // someone else is there), expect=<text> (passes when a line with it comes from another player), invite=<name> (a
    // lobby host invites them), invited=accept|decline|ignore (answers an invite as said), noplay=1 (a lobby test
    // ends once an invite was answered, no match played)
    void setTestDuel(bool duel) { test_.duel = duel; }
    void setTestExtras(const QString& players, const QString& say, const QString& expect, const QString& invite,
                       const QString& invited, bool noPlay);
    // more: lobby=watch (join the lobby to watch, the code file's or the list's first) with watch_after=<s> (only once
    // its match has run that long: a late viewer); watch=<n> (passes once n lobby matches were watched to their end,
    // each with the server's result and no checkpoint out of step); koth=1 (the host makes a King of the Hill lobby,
    // joiners wait in line when it is full); rate=<0-10> (rates each win it may)
    void setTestWatch(int watchMatches, int watchAfter, bool koth, int rate);

    // --online-test tour=host|join|quick [size=8|16] [double=1] [start=<players>] [codefile=<file>] [expect_place=<n>]:
    // makes, joins or quick-joins a tournament, says ready for each of its matches and passes once it is over (its
    // results are printed; expect_place= fails the test when this player did not end there)
    void setTournamentTest(const QString& role, int size, bool isDouble, int startAt, int expectPlace,
                           const QString& codeFile, bool watch = false);

    MatchController* controller() const { return match_; }
    ServerClient* server() const { return server_; }
    QObject* tournaments() const;

signals:
    void changed();
    void countsChanged();
    void matchChanged();
    void tick();
    void lobbiesChanged();
    void lobbyChanged();
    void boardChanged();
    void profileChanged();
    void notice(const QString& text);  // a toast
    void signedIn();
    void matchFound();       // the accept screen, wherever the player is
    void matchOver();        // a match's result came back
    void testFinished(bool ok, const QString& why);
    void playersChanged();
    void playersChatChanged();
    void invitableChanged();
    void inviteChanged();
    void inviteReceived();  // an invite came (its card shows, wherever the player is)
    void inviteAnswered(bool accept);

private:
    void onMessage(const QJsonObject& msg);
    void fail(const QString& text);
    static QString errorText(const QString& code, const QString& fallback);
    void send(QJsonObject msg);

    ServerClient* server_;
    MatchController* match_;
    TournamentHub* tour_;
    QTimer clock_;
    bool remember_ = true;
    bool waiting_ = false;
    bool signInLost_ = false;
    bool elsewhere_ = false;
    // a search asked for (or cut off by a dropped connection) while the saved sign-in was on its way: it starts once
    // signed in (runPendingSearch)
    QString pendingGame_;
    bool pendingRanked_ = false;
    bool runPendingSearch();
    void setPendingSearch(const QString& game, bool ranked = false);
    QString error_;
    int onlineCount_ = 0;
    QVariantMap gameCounts_;
    qint64 foundAt_ = 0, seriesAt_ = 0;  // when match_found and the series' state came (ms since epoch)
    QVariantMap result_;
    QVariantMap lastSeries_;  // the series' last state, kept once it is over (its outcome, the Elo it moved)
    QStringList pending_;     // a sign-in asked for while offline: {"login" or "register", name, password}
    QVariantList lobbies_;
    QVariantMap lobby_;
    qint64 lobbyAt_ = 0;      // when the lobby's state came (ms since epoch): its countdowns count from then
    bool standDown_ = false;  // un-ready once the lobby's match is over (standDown)
    QJsonObject joinToPlay_;  // a plain join to play, watched instead if both places were taken meanwhile
    qint64 joinToPlayAt_ = 0;
    QString ratedMatch_;      // King of the Hill: the match whose winner this player rated (or let go)
    QString tourWatch_;       // the tournament match watched (watchMatch), its node; until the watch ends
    int lastPhase_ = 0;       // MatchController's phase before its last change
    QString watchError_;      // what the watching game said went wrong (its error line), for the toast
    void onPhase(int phase, const QString& text);
    void onGameLine(const QString& line);
    QVariantMap me() const;   // this player's entry in the lobby's members
    QVariantMap board_;
    QVariantMap profile_;
    QVariantMap myProfile_;
    // presence, PLAYERS ONLINE, invites
    QString presenceSent_;    // "game|playing" the server has
    QString presenceGame_, presencePlaying_;
    QString playersGame_;     // the room open ("" none)
    QVariantMap players_;
    QVariantList playersChat_;
    QList<qint64> chatSent_;  // when this player's chat lines went out: the server's rate limit, kept to by the client
    QVariantList invitable_;
    QVariantMap invitation_;
    qint64 inviteUntil_ = 0;  // ms since epoch: the invite runs out
    void sendPresence();
    void sendPlayersOpen();
    void onPlayersMessage(const QJsonObject& msg);
    void onInviteMessage(const QJsonObject& msg);
    void testPlayersStep();
    // --online-test
    struct Test {
        bool on = false;
        bool accept = true;  // accept=0: a found match is left unanswered (a test of what nobody answering does)
        QString name, password, game;
        bool ranked = false;
        int matches = 1, played = 0;
        bool triedRegister = false;
        bool started = false;  // its search or lobby went out (a remembered sign-in and the password both sign in)
        QString lobby;  // "host", "join" or empty (a queue search)
        QString mode = QStringLiteral("kombat");
        QString codeFile;  // the host writes its lobby's code there, the joiner reads it
        bool codeShared = false, joining = false;
        QString players, say, expect, invite, invited;
        bool noPlay = false, said = false, sawOther = false, gotLine = false, inviteSent = false, joinedOnce = false;
        int watchMatches = 0, watched = 0, watchAfter = 0, rate = -1, checks = 0;
        bool tourWatch = false;  // tourwatch=1: a tournament copy must also have watched a bracket match to its end
        bool koth = false, done = false, duel = false;  // duel=1: the host's lobby is a private match
        qint64 inMatchSince = 0;
        QHash<QString, QString> gameResult, serverResult;  // by match: the watching game's result, spectate_end's
        QString lastKoth;  // the King of the Hill state last logged
    } test_;
    QTimer testPoll_;   // a joining test looks for its lobby
    void testStep();
    void testWatchStep();
    void testMaybeDone();
};
