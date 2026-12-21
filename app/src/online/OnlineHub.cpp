#include "OnlineHub.h"

#include "../Settings.h"
#include "AppPaths.h"
#include "MatchController.h"
#include "ServerClient.h"
#include "TournamentHub.h"

#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QMetaEnum>

namespace {
Settings* S() { return Settings::instance(); }
qint64 Now() { return QDateTime::currentMSecsSinceEpoch(); }
QString Str(const QJsonObject& o, const char* key) { return o.value(QLatin1String(key)).toString(); }
}  // namespace

OnlineHub::OnlineHub(QObject* parent) : QObject(parent)
{
    server_ = new ServerClient(this);
    match_ = new MatchController(server_, this);
    tour_ = new TournamentHub(server_, match_, this);
    connect(tour_, &TournamentHub::watchRequested, this,
            [this](const QString& game, const QString& node) { watchMatch(game, node); });
    connect(tour_, &TournamentHub::stopWatchRequested, this, &OnlineHub::stopWatching);
    tour_->setBusyCheck([this]() -> QString {
        if (!lobby_.isEmpty())
            return tr("You are in a lobby: leave it first.");
        if (match_->phase() != MatchController::Phase::Idle)
            return tr("You are searching or in a match: finish or cancel it first.");
        return {};
    });
    connect(tour_, &TournamentHub::notice, this, &OnlineHub::notice);
    connect(tour_, &TournamentHub::testFinished, this, [this](bool ok, const QString& why) {
        if (!ok || !test_.tourWatch) {
            emit testFinished(ok, why);
            return;
        }
        // tourwatch=1: a match being watched ends in the watching game a moment after the server has it over. A
        // watch out of step, or ending otherwise than the players' match, has failed the test already; how many ended
        // as they should is said (tools/py/arcade_tourbots.py --watch wants one at least, from any copy)
        const int wait = match_->phase() == MatchController::Phase::Watching ? 20000 : 0;
        QTimer::singleShot(wait, this, [this, why] {
            emit testFinished(true, test_.watched > 0
                                        ? QStringLiteral("%1; watched %2 bracket match(es) to the end, %3 checkpoints equal")
                                              .arg(why).arg(test_.watched).arg(test_.checks)
                                        : why + QStringLiteral("; watched no bracket match to its end"));
        });
    });

    connect(server_, &ServerClient::stateChanged, this, [this] {
        if (!server_->isOnline())
            waiting_ = false;
        // a search the server forgot with the connection (MatchController's handler, connected first, has ended it):
        // the same search again once this is signed in again, which it does by itself
        if (server_->state() == ServerClient::State::Offline && match_->takeLostSearch() && server_->canResume() &&
            !test_.on) {
            setPendingSearch(match_->lastRequest().game, match_->lastRequest().ranked);
            applog::write(QStringLiteral("hub: the server connection dropped during a search: it starts again once "
                                         "signed in again"));
            emit notice(tr("Lost the server for a moment: the search starts again as soon as you are back."));
        }
        emit changed();
    });
    connect(server_, &ServerClient::message, this, &OnlineHub::onMessage);
    connect(server_, &ServerClient::connectionError, this, [this](const QString& text) { fail(text); });
    connect(server_, &ServerClient::untrustedCertificate, this, [this](const QString& fp) {
        fail(tr("The server's certificate (%1) is not the one this app trusts.")
                 .arg(ServerClient::prettyFingerprint(fp)));
    });
    connect(server_, &ServerClient::loggedIn, this, [this](const QJsonObject& account) {
        waiting_ = false;
        error_.clear();
        signInLost_ = false;
        elsewhere_ = false;
        S()->setPlayerName(Str(account, "name"));
        S()->setToken(remember_ ? Str(account, "token") : QString());
        send({{QStringLiteral("type"), QStringLiteral("online")}});
        loadProfile();
        presenceSent_.clear();  // the server forgot it with the old connection
        sendPresence();
        if (!playersGame_.isEmpty())
            sendPlayersOpen();
        emit changed();
        emit signedIn();
        if (runPendingSearch())
            return;
        if (test_.on && tour_->testSignedIn())  // a tournament test
            return;
        if (test_.on && !test_.players.isEmpty()) {
            setPresence(test_.players, test_.players);
            openPlayers(test_.players);
        }
        if (test_.on && test_.lobby.isEmpty() && test_.players.isEmpty() && !test_.invited.isEmpty()) {
            setPresence(test_.game, test_.game);  // waits to be invited: free, in the game
            test_.started = true;
            return;
        }
        if (test_.on && !test_.started && test_.players.isEmpty()) {
            test_.started = true;
            setPresence(test_.game, test_.game);
            if (test_.lobby == QLatin1String("host"))
                QTimer::singleShot(500, this, [this] {
                    createLobby(test_.game, test_.mode, QString(), test_.koth, test_.duel, false);
                });
            else if (test_.lobby == QLatin1String("join") || test_.lobby == QLatin1String("watch"))
                testPoll_.start(1000);
            else
                QTimer::singleShot(500, this, [this] { search(test_.game, test_.ranked); });
        }
    });
    testPoll_.setInterval(1000);
    connect(&testPoll_, &QTimer::timeout, this, [this] {
        if (!lobby_.isEmpty()) {
            testPoll_.stop();
        } else if (test_.lobby == QLatin1String("watch")) {
            testWatchStep();
        } else if (!test_.codeFile.isEmpty()) {
            QFile f(test_.codeFile);
            const QString code = f.open(QIODevice::ReadOnly) ? QString::fromLatin1(f.readAll()).trimmed() : QString();
            if (code.size() == 5 && !test_.joining) {
                test_.joining = true;
                joinLobby(code);
            }
        } else {
            refreshLobbies(test_.game);
        }
    });
    connect(server_, &ServerClient::loggedOut, this, [this] {
        myProfile_.clear();
        emit profileChanged();
        tour_->reset();
        lobby_.clear();
        emit lobbyChanged();
        presenceSent_.clear();
        players_.clear();
        invitation_.clear();
        invitable_.clear();
        emit playersChanged();
        emit inviteChanged();
        emit changed();
    });
    connect(server_, &ServerClient::resumeFailed, this, [this](bool tokenRefused) {
        waiting_ = false;
        const bool searchWaited = !pendingGame_.isEmpty();
        setPendingSearch(QString());
        if (tokenRefused) {
            // signed out on the server, or unused for 30 days: of no more use. Anything else that turned it down
            // passes (ServerClient tries it again, and it stays for the next start)
            S()->setToken(QString());
            signInLost_ = true;
            applog::write(QStringLiteral("hub: the server no longer has the saved sign-in: signing in again needs "
                                         "the password"));
            emit notice(tr("Your saved sign-in ran out: sign in again from a game's ONLINE."));
        } else {
            applog::write(QStringLiteral("hub: the saved sign-in was turned down again: kept for the next try"));
            if (searchWaited)
                emit notice(tr("Could not sign in to the server just now: try the search again in a minute."));
        }
        emit changed();
    });
    connect(server_, &ServerClient::kicked, this, [this](const QString&) {
        // the saved sign-in stays: this PC signs in again at its next start (or ONLINE), the other place then out.
        // (Wiping it here signed out every copy on the PC for good when two of them had signed in with it.)
        setPendingSearch(QString());
        elsewhere_ = true;
        fail(tr("Your account signed in somewhere else."));
    });

    connect(match_, &MatchController::phaseChanged, this,
            [this](MatchController::Phase p, const QString& text) { onPhase(int(p), text); });
    connect(match_, &MatchController::gameStatusChanged, this, &OnlineHub::onGameLine);
    connect(match_, &MatchController::matchFound, this, [this](const QJsonObject& found) {
        foundAt_ = Now();
        result_.clear();
        emit matchChanged();
        if (found.value(QStringLiteral("accept_required")).toBool()) {
            emit matchFound();
            // MKA_TEST_FOUND answers by itself (MatchController::testFound)
            if (test_.on && test_.accept && qEnvironmentVariableIsEmpty("MKA_TEST_FOUND"))
                QTimer::singleShot(1500, this, [this] { accept(); });
        }
    });
    connect(match_, &MatchController::matchCancelled, this, [this](const QString& reason, bool requeued) {
        static const QHash<QString, QString> why = {
            {"declined", tr("Your opponent declined.")},
            {"accept_timeout", tr("Nobody accepted in time.")},
            {"no_udp", tr("No connection could be set up.")},
            {"punch_failed", tr("The two of you could not connect.")},
            {"ping_too_high", tr("The ping between you was too high.")},
            {"ping_timeout", tr("The connection test took too long.")},
            {"peer_left", tr("Your opponent left.")}};
        QString text = why.value(reason, tr("The match was called off."));
        if (requeued)
            text += QLatin1Char(' ') + tr("Back in the queue.");
        emit notice(text);
        emit matchChanged();
    });
    connect(match_, &MatchController::matchFinished, this, [this](const QJsonObject& result) {
        result_ = result.toVariantMap();
        emit matchChanged();
        emit matchOver();
        if (!result.value(QStringLiteral("ranked")).toBool())
            loadProfile();  // a Kasual match moved this player's record (a ranked set's moves with its end, below)
        if (test_.on) {
            const QString status = Str(result, "status");
            applog::write(QStringLiteral("test: match %1, %2, winner %3")
                              .arg(Str(result, "match"), status)
                              .arg(result.value(QStringLiteral("winner")).toInt()));
            // Online Practice's matches end "practice": nothing to agree on, no record; a draw (nobody won) is played
            if (status != QLatin1String("agreed") && status != QLatin1String("practice") && status != QLatin1String("draw")) {
                emit testFinished(false, QStringLiteral("result ") + status);
                return;
            }
            test_.played++;
            testMaybeDone();
        }
    });
    connect(match_, &MatchController::seriesChanged, this, [this](const QJsonObject& series) {
        seriesAt_ = Now();
        lastSeries_ = series.toVariantMap();
        emit matchChanged();
        if (Str(series, "state") == QLatin1String("over"))
            loadProfile();  // the set's Elo and title (the player's card)
        if (!test_.on)
            return;
        const QString state = Str(series, "state");
        if (state == QLatin1String("over")) {
            emit testFinished(true, QStringLiteral("series over: ") + Str(series, "outcome"));
        } else if (state == QLatin1String("between")) {
            if (test_.played >= test_.matches)
                QTimer::singleShot(1000, this, [this] { leaveSeries(false); });  // a test searches no more
            else if (!series.value(QStringLiteral("ranked")).toBool())
                QTimer::singleShot(1000, this, [this] { rematch(); });
        }
    });

    clock_.setInterval(1000);
    connect(&clock_, &QTimer::timeout, this, [this] {
        // the server says when an invite is over (lobby_invite_gone); this only keeps a card from outliving it
        if (!invitation_.isEmpty() && Now() > inviteUntil_ + 3000) {
            invitation_.clear();
            emit inviteChanged();
        }
        emit tick();
    });
    clock_.start();

    // a remembered sign-in: on the server from the start, as the console menus show who is signed in. A PC that never
    // signed in connects at once too: its first PRESS START asks for an account while the server is there to make one
    // (the MK3D launcher asks once it is connected)
    if (!S()->token().isEmpty())
        QTimer::singleShot(1500, this, &OnlineHub::connectServer);
    else if (newHere())
        QTimer::singleShot(0, this, &OnlineHub::connectServer);
}

OnlineHub::~OnlineHub()
{
    match_->shutdown();
}

// ------------------------------------------------------------------------------------------------- properties

QString OnlineHub::state() const
{
    switch (server_->state()) {
    case ServerClient::State::Offline:
        return QStringLiteral("offline");
    case ServerClient::State::Connecting:
        return QStringLiteral("connecting");
    case ServerClient::State::Online:
        return QStringLiteral("online");
    case ServerClient::State::LoggedIn:
        return QStringLiteral("signedIn");
    }
    return QStringLiteral("offline");
}

QString OnlineHub::account() const { return server_->accountName(); }
QString OnlineHub::lastName() const { return S()->savedName(); }
bool OnlineHub::remembered() const { return !S()->token().isEmpty(); }
bool OnlineHub::signedInElsewhere() const { return elsewhere_ && server_->state() == ServerClient::State::Offline; }
bool OnlineHub::newHere() const { return S()->token().isEmpty() && S()->savedName().isEmpty(); }
QString OnlineHub::motd() const { return Str(server_->welcome(), "motd"); }

QString OnlineHub::phase() const
{
    const QMetaEnum e = QMetaEnum::fromType<MatchController::Phase>();
    return QString::fromLatin1(e.valueToKey(int(match_->phase()))).toLower();
}

QString OnlineHub::phaseText() const { return match_->phaseText(); }
QString OnlineHub::searchGame() const { return match_->lastRequest().game; }
bool OnlineHub::searchRanked() const { return match_->lastRequest().ranked; }

int OnlineHub::searchSeconds() const
{
    return match_->phase() == MatchController::Phase::Searching ? match_->searchSeconds() : 0;
}

bool OnlineHub::autoAccepted() const { return match_->autoAccepted(); }

QString OnlineHub::matchStage() const
{
    // a series' next match, a lobby's and a tournament's are not asked about
    if (!match_->currentFound().value(QStringLiteral("accept_required")).toBool())
        return QString();
    switch (match_->phase()) {
    case MatchController::Phase::Found: return QStringLiteral("found");
    case MatchController::Phase::Connecting:
        return match_->peerSeen() ? QStringLiteral("connecting") : QStringLiteral("accepted");
    case MatchController::Phase::Starting: return QStringLiteral("starting");
    default: return QString();
    }
}

QVariantMap OnlineHub::found() const { return match_->currentFound().toVariantMap(); }

int OnlineHub::acceptSeconds() const
{
    const int total = match_->currentFound().value(QStringLiteral("accept_timeout")).toInt(20);
    return qMax(0, total - int((Now() - foundAt_) / 1000));
}

QVariantMap OnlineHub::series() const { return lastSeries_; }

int OnlineHub::seriesSeconds() const
{
    const int left = lastSeries_.value(QStringLiteral("seconds_left")).toInt();
    return qMax(0, left - int((Now() - seriesAt_) / 1000));
}

bool OnlineHub::serverHas(const QString& feature) const { return server_->serverHas(feature); }

QObject* OnlineHub::tournaments() const { return tour_; }

int OnlineHub::inviteSeconds() const
{
    return invitation_.isEmpty() ? 0 : int(qMax<qint64>(0, (inviteUntil_ - Now() + 999) / 1000));
}

bool OnlineHub::lobbyReady() const { return me().value(QStringLiteral("ready")).toBool(); }

QVariantMap OnlineHub::me() const
{
    const QString name = account();
    for (const QVariant& v : lobby_.value(QStringLiteral("members")).toList()) {
        const QVariantMap m = v.toMap();
        if (m.value(QStringLiteral("name")).toString() == name)
            return m;
    }
    return {};
}

bool OnlineHub::watching() const
{
    return match_->phase() == MatchController::Phase::Watching || match_->watching();
}

bool OnlineHub::gameBusy() const { return match_->inMatch(); }

int OnlineHub::readySeconds() const
{
    const QVariant by = lobby_.value(QStringLiteral("ready_by"));
    if (!lobby_.value(QStringLiteral("koth")).toBool() || !by.isValid() || by.isNull())
        return -1;
    return int(qMax<qint64>(0, (qint64(by.toDouble() * 1000.0) - (Now() - lobbyAt_) + 999) / 1000));
}

int OnlineHub::rateSeconds() const
{
    const QVariantMap r = lobby_.value(QStringLiteral("rating")).toMap();
    if (r.isEmpty())
        return 0;
    return int(qMax<qint64>(0, (qint64(r.value(QStringLiteral("seconds")).toDouble() * 1000.0) - (Now() - lobbyAt_) + 999) / 1000));
}

// the last match's spectators rate its winner, once each, while the rating is open (MK3D LobbyPage::updateRating)
bool OnlineHub::canRate() const
{
    const QVariantMap r = lobby_.value(QStringLiteral("rating")).toMap();
    const QString mine = account();
    return !r.isEmpty() && rateSeconds() > 0 && r.value(QStringLiteral("match")).toString() != ratedMatch_ &&
           r.value(QStringLiteral("raters")).toStringList().contains(mine) &&
           !r.value(QStringLiteral("rated")).toStringList().contains(mine);
}

// the phase changes: a watch that ended for another reason than its end, or the player's stop, says why
void OnlineHub::onPhase(int phase, const QString& text)
{
    const int watchingPhase = int(MatchController::Phase::Watching);
    if (lastPhase_ == watchingPhase && phase != watchingPhase) {
        tourWatch_.clear();  // a tournament's watched match is over: nothing to stop any more
        const QString why = !watchError_.isEmpty() ? watchError_ : text;
        if (!why.startsWith(QLatin1String("Done watching")) && !why.startsWith(QLatin1String("Stopped watching")))
            emit notice(why);
        watchError_.clear();
    }
    lastPhase_ = phase;
    emit matchChanged();
    if (test_.on && !lobby_.isEmpty())
        testStep();  // a game back from the last match's end: the next match's Ready
}

// the game's status lines: a watching game's error says what went wrong (an older version's players, nothing sent)
void OnlineHub::onGameLine(const QString& line)
{
    // the checkpoints a watched match's game compared with the players' (its last line, after the park)
    if (test_.on && line.startsWith(QLatin1String("watched "))) {
        const int at = line.indexOf(QLatin1String(" checks="));
        if (at > 0)
            test_.checks += line.mid(at + 8).section(QLatin1Char(' '), 0, 0).toInt();
        applog::write(QStringLiteral("test: ") + line);
    }
    if (match_->phase() != MatchController::Phase::Watching)
        return;
    if (line.startsWith(QLatin1String("error ")) && line != QLatin1String("error exited"))
        watchError_ = line.mid(6);
    if (!test_.on)
        return;
    const QHash<QString, QString> keys = [&] {
        QHash<QString, QString> k;
        for (const QString& t : line.split(QLatin1Char(' '), Qt::SkipEmptyParts).mid(1))
            if (t.contains(QLatin1Char('=')))
                k.insert(t.section(QLatin1Char('='), 0, 0), t.section(QLatin1Char('='), 1));
        return k;
    }();
    const QString st = line.section(QLatin1Char(' '), 0, 0);
    if (st == QLatin1String("result")) {
        test_.gameResult.insert(keys.value(QStringLiteral("match")), QStringLiteral("%1 %2-%3")
                                                                     .arg(keys.value(QStringLiteral("winner")),
                                                                          keys.value(QStringLiteral("p1_rounds")),
                                                                          keys.value(QStringLiteral("p2_rounds"))));  // (a draw: winner 0)
        testWatchStep();
    } else if (st == QLatin1String("desync") || (st == QLatin1String("error") && line != QLatin1String("error exited"))) {
        emit testFinished(false, QStringLiteral("watching: ") + line);
    }
}

// ---------------------------------------------------------------------------------------- connection, account

void OnlineHub::connectServer()
{
    if (server_->state() != ServerClient::State::Offline)
        return;
    error_.clear();
    const QString token = S()->token();
    if (!token.isEmpty())
        server_->setResumeToken(token);
    waiting_ = server_->canResume();
    server_->connectTo(S()->server(), S()->fingerprint());
    emit changed();
}

void OnlineHub::signIn(const QString& name, const QString& password, bool remember)
{
    signInLost_ = false;
    remember_ = remember;
    error_.clear();
    waiting_ = true;
    if (server_->isOnline()) {
        server_->login(name.trimmed(), password);
    } else {
        pending_ = {QStringLiteral("login"), name.trimmed(), password};
        connectServer();
    }
    emit changed();
}

void OnlineHub::createAccount(const QString& name, const QString& password, bool remember)
{
    remember_ = remember;
    error_.clear();
    waiting_ = true;
    if (server_->isOnline()) {
        server_->registerAccount(name.trimmed(), password);
    } else {
        pending_ = {QStringLiteral("register"), name.trimmed(), password};
        connectServer();
    }
    emit changed();
}

void OnlineHub::signOut()
{
    setPendingSearch(QString());
    match_->cancelSearch(tr("because the player signed out"));
    if (!lobby_.isEmpty())
        leaveLobby();
    S()->setToken(QString());
    server_->logout();
    profile_.clear();
    myProfile_.clear();
    emit profileChanged();
    emit changed();
}

void OnlineHub::clearError()
{
    if (error_.isEmpty())
        return;
    error_.clear();
    emit changed();
}

void OnlineHub::fail(const QString& text)
{
    waiting_ = false;
    error_ = text;
    emit changed();
    emit notice(text);
    if (test_.on)
        emit testFinished(false, text);
}

void OnlineHub::send(QJsonObject msg)
{
    if (server_->send(std::move(msg)) < 0)
        emit notice(tr("Not connected to the server."));
}

QString OnlineHub::errorText(const QString& code, const QString& fallback)
{
    // the server's own words for these say more (which places are taken, what to do), and name no other app
    if ((code == QLatin1String("lobby_full") || code == QLatin1String("busy")) && !fallback.isEmpty())
        return fallback;
    static const QHash<QString, QString> text = {
        {"update_needed", tr("Update Ultimate Arcade Online to play in a King of the Hill lobby.")},
        {"no_match", tr("No match is on there.")},
        {"not_host", tr("Only the lobby's host can do that.")},
        {"rating_closed", tr("That match can no longer be rated.")},
        {"bad_login", tr("Wrong name or password.")},
        {"bad_token", tr("Sign in again.")},
        {"bad_name", tr("A name is 3 to 16 letters, digits, - or _.")},
        {"bad_password", tr("A password is 6 to 128 characters.")},
        {"name_taken", tr("That name is taken.")},
        {"rate_limited", tr("Too many tries: wait a few minutes.")},
        {"not_logged_in", tr("Sign in first.")},
        {"busy", tr("You are already searching, in a lobby or in a match.")},
        {"bad_game", tr("The server does not have this game.")},
        {"bad_mode", tr("That mode is not open for this game.")},
        {"bad_region", tr("Unknown region.")},
        {"no_such_lobby", tr("That lobby is gone.")},
        {"lobby_full", tr("That lobby is full.")},
        {"bad_lobby_password", tr("Wrong lobby password.")},
        {"not_ready", tr("Both players must be ready.")},
        {"not_in_lobby", tr("You are not in a lobby.")},
        {"slow_down", tr("Slow down.")},
        {"no_such_account", tr("No such player.")},
        {"bad_product", tr("The server does not host the arcade games yet.")},
        {"not_in_room", tr("Open the players list first.")},
        {"no_such_invite", tr("That invite is over.")},
    };
    return text.value(code, fallback.isEmpty() ? code : fallback);
}

void OnlineHub::onMessage(const QJsonObject& msg)
{
    const QString type = Str(msg, "type");
    if (tour_->handleMessage(msg))  // tournaments (TournamentHub)
        return;
    if (type == QLatin1String("welcome")) {
        if (!pending_.isEmpty()) {
            const QStringList p = pending_;
            pending_.clear();
            if (p[0] == QLatin1String("login"))
                server_->login(p[1], p[2]);
            else
                server_->registerAccount(p[1], p[2]);
        }
        emit changed();
    } else if (type == QLatin1String("online")) {
        onlineCount_ = msg.value(QStringLiteral("count")).toInt();
        gameCounts_ = msg.value(QStringLiteral("games")).toObject().toVariantMap();
        emit countsChanged();
    } else if (type == QLatin1String("lobbies")) {
        lobbies_ = msg.value(QStringLiteral("lobbies")).toArray().toVariantList();
        emit lobbiesChanged();
        if (test_.on && test_.lobby == QLatin1String("join") && lobby_.isEmpty()) {
            for (const QVariant& v : lobbies_) {
                const QVariantMap l = v.toMap();
                if (l.value(QStringLiteral("game")).toString() == test_.game) {
                    joinLobby(l.value(QStringLiteral("id")).toString());
                    break;
                }
            }
        }
    } else if (type == QLatin1String("lobby")) {
        joinToPlay_ = {};
        lobby_ = msg.value(QStringLiteral("lobby")).toObject().toVariantMap();
        lobbyAt_ = Now();
        // a player now (a plain lobby): nothing more to watch. King of the Hill calls a spectator up while their game
        // may still play the end of the match they watched: it plays on, and Ready waits for it (gameBusy)
        const QVariantMap mine = me();
        if (!mine.isEmpty() && !mine.value(QStringLiteral("spectator")).toBool() &&
            !lobby_.value(QStringLiteral("koth")).toBool())
            match_->stopWatching();
        emit lobbyChanged();
        emit tick();  // its countdowns (ready_by, the rating's) start again from this state
        if (standDown_ && lobby_.value(QStringLiteral("state")).toString() != QLatin1String("in_match")) {
            standDown_ = false;
            if (lobbyReady())
                setReady(false);
        }
        if (test_.on && !test_.lobby.isEmpty()) {
            if (test_.lobby == QLatin1String("host") && !test_.codeFile.isEmpty() && !test_.codeShared) {
                QFile f(test_.codeFile);
                if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                    f.write(lobby_.value(QStringLiteral("id")).toString().toLatin1());
                    test_.codeShared = true;
                }
            }
            testStep();
        }
        if (test_.on && !test_.invite.isEmpty() && !test_.inviteSent && !lobby_.isEmpty())
            QTimer::singleShot(1000, this, [this] { testPlayersStep(); });
        if (test_.on)
            testWatchStep();
        if (test_.on && test_.noPlay && test_.invited == QLatin1String("accept") && test_.invite.isEmpty() &&
            !lobby_.isEmpty() && !test_.joinedOnce) {  // the invited player's test: in the lobby is the end
            test_.joinedOnce = true;
            QTimer::singleShot(1500, this, [this] {
                leaveLobby();
                emit testFinished(true, QStringLiteral("joined the lobby it was invited to"));
            });
        }
    } else if (type == QLatin1String("lobby_chat")) {
        if (msg.value(QStringLiteral("lobby")).toString() == lobby_.value(QStringLiteral("id")).toString()) {
            QVariantList chat = lobby_.value(QStringLiteral("chat")).toList();
            chat.append(QVariantMap{{"from", Str(msg, "from")}, {"text", Str(msg, "text")}});
            while (chat.size() > 30)
                chat.removeFirst();
            lobby_.insert(QStringLiteral("chat"), chat);
            emit lobbyChanged();
        }
    } else if (type == QLatin1String("lobby_left")) {
        lobby_.clear();
        ratedMatch_.clear();
        match_->stopWatching();
        match_->closeGameWhenIdle();
        emit lobbyChanged();
    } else if (type == QLatin1String("lobby_rated")) {
        emit notice(tr("You gave %1 %2 respect for that win.").arg(Str(msg, "winner")).arg(msg.value(QStringLiteral("score")).toInt()));
        if (test_.on)
            applog::write(QStringLiteral("test: rated %1 %2").arg(Str(msg, "winner")).arg(msg.value(QStringLiteral("score")).toInt()));
    } else if (type == QLatin1String("spectate") || type == QLatin1String("spectate_end")) {
        if (test_.on && type == QLatin1String("spectate_end")) {
            // the players' result, as the server has it: the watching game's own must be the same
            test_.serverResult.insert(Str(msg, "match"), QStringLiteral("%1 %2-%3 %4")
                                                             .arg(msg.value(QStringLiteral("winner")).toInt())
                                                             .arg(msg.value(QStringLiteral("p1_rounds")).toInt())
                                                             .arg(msg.value(QStringLiteral("p2_rounds")).toInt())
                                                             .arg(Str(msg, "status")));
            testWatchStep();
        } else if (test_.on) {
            applog::write(QStringLiteral("test: to watch %1, %2 vs %3").arg(Str(msg, "match"), Str(msg, "p1_name"), Str(msg, "p2_name")));
        }
    } else if (type == QLatin1String("match_peer")) {
        // Hide my IP address (Settings, ONLINE): the match went through the server, and the ping that way is too
        // high to play well, so the server lets the two try each other directly, which shows this player's address.
        // The player is told; "Yes, always" never gets here (the server does not try those directly)
        if (Str(msg, "direct_why") == QLatin1String("relay_ping") && msg.value(QStringLiteral("relay_mine")).toBool() &&
            Str(msg, "match") == Str(match_->currentFound(), "match"))
            emit notice(tr("The ping through the server was too high: trying directly, which shows your IP address. "
                           "Settings, ONLINE can forbid it."));
    } else if (type == QLatin1String("leaderboard")) {
        board_ = msg.toVariantMap();
        emit boardChanged();
    } else if (type == QLatin1String("profile")) {
        profile_ = msg.toVariantMap();
        if (!account().isEmpty() && Str(msg, "name").compare(account(), Qt::CaseInsensitive) == 0)
            myProfile_ = profile_;
        emit profileChanged();
    } else if (type == QLatin1String("players") || type == QLatin1String("players_chat")) {
        onPlayersMessage(msg);
    } else if (type.startsWith(QLatin1String("lobby_invit"))) {
        onInviteMessage(msg);
    } else if (type == QLatin1String("notice")) {
        emit notice(Str(msg, "text"));
    } else if (type == QLatin1String("error")) {
        const QString code = Str(msg, "code"), re = Str(msg, "re");
        QString text = errorText(code, Str(msg, "message"));
        // the server's own words say more here (who is busy, how long until the next invite)
        if (re.startsWith(QLatin1String("lobby_invite")) && code != QLatin1String("not_invitable") && !Str(msg, "message").isEmpty())
            text = Str(msg, "message");
        if ((re == QLatin1String("login") || re == QLatin1String("register")) && code == QLatin1String("busy") &&
            server_->isLoggedIn()) {
            // the remembered sign-in got there first: signed in all the same
            waiting_ = false;
            emit changed();
        } else if (re == QLatin1String("login") || re == QLatin1String("register")) {
            if (test_.on && code == QLatin1String("bad_login") && !test_.triedRegister) {
                // a test account seen for the first time: create it
                test_.triedRegister = true;
                server_->registerAccount(test_.name, test_.password);
                return;
            }
            fail(text);
        } else if (re == QLatin1String("auth")) {
            waiting_ = server_->resuming();  // tried again in a moment (ServerClient), or not
            emit changed();
        } else if (re == QLatin1String("lobby_ready")) {
            emit notice(text);
            emit lobbyChanged();
        } else if (re == QLatin1String("lobby_join") && code == QLatin1String("lobby_full") && !joinToPlay_.isEmpty() &&
                   Now() - joinToPlayAt_ < 10000) {
            // both places to play were taken since the list showed it: watched instead, as MK3D's launcher does (its
            // room then says so; Online Practice, which nobody watches, refuses that in the server's words)
            QJsonObject again = joinToPlay_;
            joinToPlay_ = {};
            again.insert(QStringLiteral("spectate"), true);
            applog::write(QStringLiteral("hub: lobby %1 has its two players: joining it to watch").arg(Str(again, "lobby")));
            send(again);
        } else if (re == QLatin1String("lobby_rate")) {
            // a rating refused (closed, not one of its spectators, rated already): nothing to say (MK3D 2.0.12)
        } else if (re == QLatin1String("tournament_watch")) {
            // that match ended (or this player has one of their own): nothing is watched, nothing to stop later
            const bool asked = !tourWatch_.isEmpty();
            tourWatch_.clear();
            if (asked)
                emit notice(Str(msg, "message").isEmpty() ? text : Str(msg, "message"));
        } else if (re == QLatin1String("players_chat")) {
            emit notice(code == QLatin1String("slow_down") ? tr("Slow down: wait a moment between lines.") : text);
        } else if (re == QLatin1String("players_open")) {
            playersGame_.clear();  // not opened: asked for again with the next sign-in or opening
            emit playersChanged();
            emit notice(text);
        } else if (re == QLatin1String("presence")) {
            presenceSent_.clear();  // sent again at the next change
        } else if (re == QLatin1String("lobby_invite") && code == QLatin1String("not_invitable") &&
                   Str(msg, "message").contains(QLatin1String("Project 3DO"))) {
            // the server's text names the MK3D app: this one is Ultimate Arcade Online
            emit notice(tr("%1 needs the newest Ultimate Arcade Online to get invites.")
                            .arg(Str(msg, "message").section(QStringLiteral(" needs"), 0, 0)));
        } else if (code != QLatin1String("idle")) {
            emit notice(text);
            if (test_.on && re == QLatin1String("queue_join"))
                emit testFinished(false, QStringLiteral("queue_join: ") + code);
        }
    }
}

// ------------------------------------------------------------------------------------------------ matchmaking

bool OnlineHub::search(const QString& game, bool ranked)
{
    QueueRequest req;
    req.game = game;
    req.mode = QStringLiteral("kombat");
    req.region = S()->region();
    req.character = QString();  // both pick on the game's select screen
    req.ranked = ranked;
    req.maxPing = S()->maxPing();
    req.delay = cfg::inputDelay();
    req.deathTraps = false;
    if (!server_->isLoggedIn() && (server_->canResume() || remembered()) && !test_.on) {
        // the connection dropped a moment ago, or the saved sign-in is still on its way: the search starts once
        // signed in, not "Sign in first." to a player whose name the menus show
        setPendingSearch(game, ranked);
        if (server_->state() == ServerClient::State::Offline)
            connectServer();
        else if (server_->state() == ServerClient::State::Online && !server_->resuming())
            server_->resumeNow();
        waiting_ = true;
        applog::write(QStringLiteral("hub: a %1 search waits for the sign-in").arg(game));
        emit notice(tr("Signing in to the server: your search starts in a moment."));
        emit changed();
        return true;
    }
    QString err;
    if (!match_->findMatch(req, &err)) {
        emit notice(err);
        return false;
    }
    result_.clear();
    lastSeries_.clear();
    emit matchChanged();
    return true;
}

void OnlineHub::cancelSearch()
{
    setPendingSearch(QString());
    match_->cancelSearch();
}

bool OnlineHub::runPendingSearch()
{
    if (pendingGame_.isEmpty())
        return false;
    const QString game = pendingGame_;
    const bool ranked = pendingRanked_;
    setPendingSearch(QString());
    if (match_->phase() != MatchController::Phase::Idle || !lobby_.isEmpty())
        return false;
    applog::write(QStringLiteral("hub: signed in: the %1 search that waited for it starts").arg(game));
    return search(game, ranked);
}

void OnlineHub::setPendingSearch(const QString& game, bool ranked)
{
    if (pendingGame_ == game && (game.isEmpty() || pendingRanked_ == ranked))
        return;
    pendingGame_ = game;
    pendingRanked_ = ranked;
    emit matchChanged();
}
void OnlineHub::accept() { match_->accept(); }
void OnlineHub::decline() { match_->decline(tr("by the player")); }
void OnlineHub::declineAndSearchOn() { match_->declineAndSearchOn(); }
void OnlineHub::rematch() { match_->seriesReady(true, QStringLiteral("rematch")); }
bool OnlineHub::willSearchOn() const { return match_->willSearchOn(); }
void OnlineHub::leaveSeries(bool searchOn)
{
    if (!searchOn)
        setPendingSearch(QString());  // out of the screen: nothing searches afterwards, a search waiting for the sign-in neither
    match_->leaveSeries(searchOn);
}

void OnlineHub::clearResult()
{
    result_.clear();
    if (lastSeries_.value(QStringLiteral("state")).toString() == QLatin1String("over"))
        lastSeries_.clear();
    emit matchChanged();
}

// ------------------------------------------------------------------------------------------------------ lobbies

void OnlineHub::refreshLobbies(const QString& game)
{
    QJsonObject msg{{QStringLiteral("type"), QStringLiteral("lobby_list")}};
    if (!game.isEmpty())
        msg.insert(QStringLiteral("game"), game);
    send(msg);
}

void OnlineHub::createLobby(const QString& game, const QString& mode, const QString& password, bool koth, bool duel,
                            bool openToAll)
{
    // King of the Hill: Kombat only (Online Practice is for two), and a server that has it
    koth = koth && mode != QLatin1String("sparring") && server_->serverHas(QStringLiteral("koth"));
    // a private match: Kombat, no King of the Hill, no password, and a server that has it
    duel = duel && !koth && mode == QLatin1String("kombat") && server_->serverHas(QStringLiteral("duel"));
    QJsonObject msg{{QStringLiteral("type"), QStringLiteral("lobby_create")},
                    {QStringLiteral("name"), tr("%1's lobby").arg(account())},
                    {QStringLiteral("game"), game},
                    {QStringLiteral("mode"), mode},
                    {QStringLiteral("password"), password},
                    {QStringLiteral("rounds"), 3},
                    {QStringLiteral("region"), S()->region()},
                    {QStringLiteral("character"), QString()},
                    {QStringLiteral("death_traps"), false},
                    {QStringLiteral("koth"), koth},
                    {QStringLiteral("link"), server_->linkType()}};
    if (duel) {
        msg.insert(QStringLiteral("duel"), true);
        msg.insert(QStringLiteral("private"), !openToAll);
        msg.insert(QStringLiteral("password"), QString());  // none (the server drops one)
    }
    if (match_->serverRttMs() >= 0)
        msg.insert(QStringLiteral("server_rtt"), match_->serverRttMs());
    send(msg);
}

void OnlineHub::joinLobby(const QString& id, const QString& password)
{
    QJsonObject msg{{QStringLiteral("type"), QStringLiteral("lobby_join")},
                    {QStringLiteral("lobby"), id.trimmed().toUpper()},
                    {QStringLiteral("password"), password},
                    {QStringLiteral("character"), QString()},
                    {QStringLiteral("spectate"), false},
                    {QStringLiteral("link"), server_->linkType()}};
    if (match_->serverRttMs() >= 0)
        msg.insert(QStringLiteral("server_rtt"), match_->serverRttMs());
    // a King of the Hill lobby puts a late player in line: only a plain one's join may be watched instead
    bool hill = false;
    for (const QVariant& v : lobbies_)
        if (v.toMap().value(QStringLiteral("id")).toString() == Str(msg, "lobby"))
            hill = v.toMap().value(QStringLiteral("koth")).toBool();
    joinToPlay_ = hill ? QJsonObject() : msg;
    joinToPlayAt_ = Now();
    send(msg);
}

void OnlineHub::watchLobby(const QString& id, const QString& password)
{
    QJsonObject msg{{QStringLiteral("type"), QStringLiteral("lobby_join")},
                    {QStringLiteral("lobby"), id.trimmed().toUpper()},
                    {QStringLiteral("password"), password},
                    {QStringLiteral("character"), QString()},
                    {QStringLiteral("spectate"), true},
                    {QStringLiteral("link"), server_->linkType()}};
    if (match_->serverRttMs() >= 0)
        msg.insert(QStringLiteral("server_rtt"), match_->serverRttMs());
    joinToPlay_ = {};
    send(msg);
}

void OnlineHub::setRole(const QString& role)
{
    if (lobby_.isEmpty() || (role != QLatin1String("player") && role != QLatin1String("spectator")))
        return;
    // to play in a plain lobby its game is needed for it; King of the Hill's line keeps watching until its turn
    if (role == QLatin1String("player") && !lobby_.value(QStringLiteral("koth")).toBool())
        match_->stopWatching();
    send({{QStringLiteral("type"), QStringLiteral("lobby_role")}, {QStringLiteral("role"), role}});
}

bool OnlineHub::watchMatch(const QString& game, const QString& node)
{
    if (node.isEmpty() || !server_->isLoggedIn())
        return false;
    // the game is up before the match comes (MK3D's tournament WATCH): one busy with a match of its own says so
    QString err;
    if (!match_->prepareGame(game, &err)) {
        emit notice(err);
        return false;
    }
    tourWatch_ = node;
    send({{QStringLiteral("type"), QStringLiteral("tournament_watch")}, {QStringLiteral("match"), node}});
    return true;
}

void OnlineHub::stopWatching()
{
    match_->stopWatching();
    if (!tourWatch_.isEmpty()) {
        tourWatch_.clear();
        send({{QStringLiteral("type"), QStringLiteral("tournament_watch")}, {QStringLiteral("match"), QString()}});
    }
}

void OnlineHub::rate(int score)
{
    const QVariantMap r = lobby_.value(QStringLiteral("rating")).toMap();
    if (r.isEmpty())
        return;
    ratedMatch_ = r.value(QStringLiteral("match")).toString();
    if (score >= 0 && score <= 10 && server_->isLoggedIn())
        send({{QStringLiteral("type"), QStringLiteral("lobby_rate")}, {QStringLiteral("match"), ratedMatch_},
              {QStringLiteral("score"), score}});
    emit tick();  // the rating's card goes at once
}

void OnlineHub::leaveLobby()
{
    match_->stopWatching();  // the server stops the feed; the game would play on until its inputs ran out
    send({{QStringLiteral("type"), QStringLiteral("lobby_leave")}});
}

void OnlineHub::setReady(bool ready)
{
    if (lobby_.isEmpty())
        return;
    if (ready) {
        // the game still plays (or shows) the last match, played or watched: it takes the next once back
        if (match_->inMatch()) {
            emit notice(tr("Your game is still showing the last match: Ready once it is done."));
            return;
        }
        QString err;
        if (!match_->prepareGame(lobby_.value(QStringLiteral("game")).toString(), &err)) {
            emit notice(err);
            return;
        }
    }
    QJsonObject msg{{QStringLiteral("type"), QStringLiteral("lobby_ready")},
                    {QStringLiteral("ready"), ready},
                    {QStringLiteral("delay"), cfg::inputDelay()},
                    {QStringLiteral("relay"), cfg::hideIp()},
                    {QStringLiteral("hide_always"), cfg::hideIpAlways()},
                    {QStringLiteral("link"), server_->linkType()}};
    if (match_->serverRttMs() >= 0)
        msg.insert(QStringLiteral("server_rtt"), match_->serverRttMs());
    send(msg);
}

void OnlineHub::standDown()
{
    if (lobby_.isEmpty())
        return;
    if (lobby_.value(QStringLiteral("state")).toString() == QLatin1String("in_match")) {
        standDown_ = true;  // once the server has the match's end
        return;
    }
    if (lobbyReady())
        setReady(false);
}

void OnlineHub::chat(const QString& text)
{
    const QString t = text.trimmed().left(200);
    if (!t.isEmpty())
        send({{QStringLiteral("type"), QStringLiteral("lobby_chat")}, {QStringLiteral("text"), t}});
}

// --------------------------------------------------------------------------------------- leaderboard, profile

void OnlineHub::loadBoard(const QString& game, const QString& by)
{
    send({{QStringLiteral("type"), QStringLiteral("leaderboard")},
          {QStringLiteral("game"), game},
          {QStringLiteral("mode"), QStringLiteral("kombat")},
          {QStringLiteral("limit"), 100},
          {QStringLiteral("offset"), 0},
          {QStringLiteral("by"), by == QLatin1String("respect") ? by : QStringLiteral("elo")}});
}

void OnlineHub::loadProfile(const QString& name)
{
    QJsonObject msg{{QStringLiteral("type"), QStringLiteral("profile")}};
    if (!name.isEmpty())
        msg.insert(QStringLiteral("name"), name);
    send(msg);
}


// ----------------------------------------------------------------------------- presence, PLAYERS ONLINE, invites

// What the server shows of this player (docs/PROTOCOL.md 1.14): `game` the game the menus are on, `playing` the one the
// player is in. The MK3D launcher sends it whenever either changes (MainWindow::sendPresence), and again after each
// sign-in; the server picks the player's lobby, search or match over it, and a player who never said is listed in
// every arcade game.
void OnlineHub::setPresence(const QString& game, const QString& playing)
{
    presenceGame_ = game;
    presencePlaying_ = playing;
    sendPresence();
}

void OnlineHub::sendPresence()
{
    if (!server_->isLoggedIn() || !server_->serverHas(QStringLiteral("players")) || presenceGame_.isEmpty())
        return;
    const QString key = presenceGame_ + QLatin1Char('|') + presencePlaying_;
    if (key == presenceSent_)
        return;
    presenceSent_ = key;
    applog::write(QStringLiteral("hub: presence %1").arg(key));
    send({{QStringLiteral("type"), QStringLiteral("presence")}, {QStringLiteral("game"), presenceGame_},
          {QStringLiteral("playing"), presencePlaying_}});
}

void OnlineHub::sendPlayersOpen()
{
    if (!server_->isLoggedIn() || !server_->serverHas(QStringLiteral("players")) || playersGame_.isEmpty())
        return;
    send({{QStringLiteral("type"), QStringLiteral("players_open")}, {QStringLiteral("game"), playersGame_}});
}

void OnlineHub::openPlayers(const QString& game)
{
    if (game != playersGame_) {
        playersChat_.clear();
        players_.clear();
        emit playersChatChanged();
    }
    playersGame_ = game;
    emit playersChanged();
    sendPlayersOpen();  // its reply: the list and the chat's last lines
}

void OnlineHub::closePlayers()
{
    if (playersGame_.isEmpty())
        return;
    playersGame_.clear();
    players_.clear();
    playersChat_.clear();
    emit playersChanged();
    emit playersChatChanged();
    if (server_->isLoggedIn())
        send({{QStringLiteral("type"), QStringLiteral("players_close")}});
}

// The server's rules (docs/PROTOCOL.md 1.14): 200 characters a line (it drops control characters and joins runs of
// spaces itself), one line per 0.5 s and 5 per 10 s. The client keeps to them, so a fast typist is told to wait
// instead of getting an error.
void OnlineHub::sayToPlayers(const QString& text)
{
    const QString t = text.simplified().left(200);
    if (t.isEmpty())
        return;
    if (playersGame_.isEmpty() || !server_->isLoggedIn()) {
        emit notice(tr("Sign in to chat."));
        return;
    }
    const qint64 now = Now();
    while (!chatSent_.isEmpty() && chatSent_.first() < now - 10000)
        chatSent_.removeFirst();
    if ((!chatSent_.isEmpty() && now - chatSent_.last() < 600) || chatSent_.size() >= 5) {
        emit notice(tr("Slow down: wait a moment between lines."));
        return;
    }
    chatSent_.append(now);
    send({{QStringLiteral("type"), QStringLiteral("players_chat")}, {QStringLiteral("text"), t}});
}

void OnlineHub::onPlayersMessage(const QJsonObject& msg)
{
    const QString game = Str(msg, "game");
    if (game != playersGame_)
        return;  // another game's room, left a moment ago
    if (Str(msg, "type") == QLatin1String("players")) {
        players_ = msg.toVariantMap();
        players_.remove(QStringLiteral("chat"));
        emit playersChanged();
        if (msg.contains(QStringLiteral("chat"))) {  // the room's last lines, as it opens
            playersChat_ = msg.value(QStringLiteral("chat")).toArray().toVariantList();
            emit playersChatChanged();
        }
        testPlayersStep();
    } else {
        playersChat_.append(QVariantMap{{"from", Str(msg, "from")},
                                        {"text", Str(msg, "text")},
                                        {"ts", msg.value(QStringLiteral("ts")).toDouble()}});
        while (playersChat_.size() > 50)
            playersChat_.removeFirst();
        emit playersChatChanged();
        testPlayersStep();
    }
}

// --------------------------------------------------------------------------------------------- lobby invites

void OnlineHub::refreshInvitable()
{
    if (lobby_.isEmpty() || !server_->isLoggedIn() || !server_->serverHas(QStringLiteral("invite")))
        return;
    send({{QStringLiteral("type"), QStringLiteral("lobby_invitable")}});
}

void OnlineHub::invite(const QString& name)
{
    if (lobby_.isEmpty()) {
        emit notice(tr("You are not in a lobby."));
        return;
    }
    if (name.trimmed().isEmpty())
        return;
    send({{QStringLiteral("type"), QStringLiteral("lobby_invite")}, {QStringLiteral("name"), name.trimmed()}});
}

// ACCEPT joins the lobby as its code does (its reply is the lobby), with the link and ping a join sends; DECLINE just
// answers. Either way the card is gone at once.
void OnlineHub::answerInvite(bool accept)
{
    if (invitation_.isEmpty())
        return;
    if (accept && !lobby_.isEmpty()) {
        emit notice(tr("You are in a lobby: leave it first."));
        return;
    }
    QJsonObject msg{{QStringLiteral("type"), QStringLiteral("lobby_invite_answer")},
                    {QStringLiteral("invite"), invitation_.value(QStringLiteral("invite")).toString()},
                    {QStringLiteral("accept"), accept}};
    if (accept) {
        msg.insert(QStringLiteral("character"), QString());
        msg.insert(QStringLiteral("link"), server_->linkType());
        if (match_->serverRttMs() >= 0)
            msg.insert(QStringLiteral("server_rtt"), match_->serverRttMs());
    }
    applog::write(QStringLiteral("hub: the lobby invite %1").arg(accept ? QStringLiteral("accepted") : QStringLiteral("declined")));
    invitation_.clear();
    inviteUntil_ = 0;
    emit inviteChanged();
    emit inviteAnswered(accept);
    send(msg);
}

void OnlineHub::onInviteMessage(const QJsonObject& msg)
{
    const QString type = Str(msg, "type");
    if (type == QLatin1String("lobby_invitable")) {
        if (!lobby_.isEmpty() && Str(msg, "lobby") == lobby_.value(QStringLiteral("id")).toString()) {
            invitable_ = msg.value(QStringLiteral("players")).toArray().toVariantList();
            emit invitableChanged();
        }
    } else if (type == QLatin1String("lobby_invite_sent")) {
        emit notice(tr("Invite sent to %1.").arg(Str(msg, "name")));
        for (QVariant& v : invitable_) {
            QVariantMap p = v.toMap();
            if (p.value(QStringLiteral("name")).toString() == Str(msg, "name")) {
                p.insert(QStringLiteral("invited"), true);
                v = p;
            }
        }
        emit invitableChanged();
        refreshInvitable();
        test_.inviteSent = true;
    } else if (type == QLatin1String("lobby_invite_result")) {
        const QString name = Str(msg, "name"), result = Str(msg, "result");
        if (result == QLatin1String("accepted"))
            emit notice(tr("%1 accepted your invite.").arg(name));
        else if (result == QLatin1String("declined"))
            emit notice(tr("%1 declined your invite.").arg(name));
        else if (result == QLatin1String("expired"))
            emit notice(tr("%1 did not answer your invite.").arg(name));
        else if (result == QLatin1String("full"))
            emit notice(tr("%1 could not join: your lobby is full.").arg(name));
        else if (result == QLatin1String("busy"))
            emit notice(tr("%1 is busy now: your invite is withdrawn.").arg(name));
        refreshInvitable();  // its row is no longer "invited" (or the player is gone from the list)
        if (test_.on && !test_.invite.isEmpty()) {
            static const QHash<QString, QString> want = {{"accept", "accepted"}, {"decline", "declined"},
                                                         {"ignore", "expired"}};
            if (result == want.value(test_.invited, QStringLiteral("accepted"))) {
                if (test_.noPlay) {
                    leaveLobby();
                    emit testFinished(true, QStringLiteral("invite of %1: %2").arg(name, result));
                }
            } else {
                emit testFinished(false, QStringLiteral("invite of %1 came out %2").arg(name, result));
            }
        }
    } else if (type == QLatin1String("lobby_invited")) {
        invitation_ = msg.toVariantMap();
        inviteUntil_ = Now() + qint64(msg.value(QStringLiteral("seconds")).toDouble(45) * 1000.0);
        applog::write(QStringLiteral("hub: a lobby invite came from %1").arg(Str(msg, "from")));
        emit inviteChanged();
        emit inviteReceived();
        if (test_.on && !test_.invited.isEmpty() && test_.invited != QLatin1String("ignore"))
            QTimer::singleShot(1500, this, [this] {
                if (invitation_.isEmpty())
                    return;
                const bool accept = test_.invited == QLatin1String("accept");
                if (accept && !test_.noPlay)
                    test_.lobby = QStringLiteral("invited");  // plays its match once both are in
                answerInvite(accept);
                if (!accept)
                    QTimer::singleShot(1500, this, [this] {
                        emit testFinished(true, QStringLiteral("invite declined"));
                    });
            });
    } else if (type == QLatin1String("lobby_invite_gone")) {
        if (Str(msg, "invite") != invitation_.value(QStringLiteral("invite")).toString())
            return;
        invitation_.clear();
        inviteUntil_ = 0;
        emit inviteChanged();
        const QString reason = Str(msg, "reason");
        if (reason == QLatin1String("lobby_gone"))
            emit notice(tr("The invite is over: that lobby is gone."));
        else if (reason == QLatin1String("expired"))
            emit notice(tr("The invite ran out."));
        if (test_.on && test_.invited == QLatin1String("ignore") && reason == QLatin1String("expired"))
            emit testFinished(true, QStringLiteral("invite ran out unanswered"));
    }  // lobby_invite_closed: the answer DECLINE, nothing to show
}

// ---------------------------------------------------------------------------------------------------- tests

// a lobby test: ready once both players are in (this one of them, not a spectator), the game is idle and matches are
// left to play
void OnlineHub::testStep()
{
    int players = 0;
    for (const QVariant& v : lobby_.value(QStringLiteral("members")).toList())
        if (!v.toMap().value(QStringLiteral("spectator")).toBool())
            players++;
    const QVariantMap mine = me();
    if (players == 2 && !mine.isEmpty() && !mine.value(QStringLiteral("spectator")).toBool() && !lobbyReady() &&
        match_->phase() == MatchController::Phase::Idle &&
        lobby_.value(QStringLiteral("state")).toString() != QLatin1String("in_match") && test_.played < test_.matches &&
        !test_.noPlay)
        QTimer::singleShot(500, this, [this] {
            const QVariantMap now = me();
            if (!lobbyReady() && !now.isEmpty() && !now.value(QStringLiteral("spectator")).toBool() &&
                match_->phase() == MatchController::Phase::Idle)
                setReady(true);
        });
}

// spectating and King of the Hill tests (setTestWatch): join to watch when it is time, count the matches watched to
// their end with the players' result, rate the wins it may, log the hill's state
void OnlineHub::testWatchStep()
{
    if (!test_.on || test_.done)
        return;
    if (lobby_.isEmpty() && !test_.tourWatch) {  // a tournament's watches come by tourwatch=1 (TournamentHub)
        if (test_.lobby != QLatin1String("watch") || test_.joining)
            return;
        // the lobby: the code file's, else the first of the game's listed
        QString id;
        if (!test_.codeFile.isEmpty()) {
            QFile f(test_.codeFile);
            id = f.open(QIODevice::ReadOnly) ? QString::fromLatin1(f.readAll()).trimmed() : QString();
            if (id.size() != 5)
                return;
        }
        QVariantMap row;
        for (const QVariant& v : lobbies_) {
            const QVariantMap l = v.toMap();
            if (l.value(QStringLiteral("game")).toString() == test_.game &&
                (id.isEmpty() || l.value(QStringLiteral("id")).toString() == id)) {
                row = l;
                break;
            }
        }
        refreshLobbies(test_.game);
        if (row.isEmpty())
            return;
        if (test_.watchAfter > 0) {
            // a late viewer: once its match has run that long
            if (row.value(QStringLiteral("state")).toString() != QLatin1String("in_match")) {
                test_.inMatchSince = 0;
                return;
            }
            if (test_.inMatchSince == 0)
                test_.inMatchSince = Now();
            if (Now() - test_.inMatchSince < qint64(test_.watchAfter) * 1000)
                return;
        }
        test_.joining = true;
        applog::write(QStringLiteral("test: joining lobby %1 to watch (%2)")
                          .arg(row.value(QStringLiteral("id")).toString(), row.value(QStringLiteral("state")).toString()));
        watchLobby(row.value(QStringLiteral("id")).toString());
        return;
    }
    // King of the Hill: its state as it changes
    if (lobby_.value(QStringLiteral("koth")).toBool()) {
        QStringList line;
        QString who;
        for (const QVariant& v : lobby_.value(QStringLiteral("members")).toList()) {
            const QVariantMap m = v.toMap();
            const QString name = m.value(QStringLiteral("name")).toString();
            if (!m.value(QStringLiteral("spectator")).toBool())
                who += (who.isEmpty() ? QString() : QStringLiteral(" vs ")) + name;
            else if (!m.value(QStringLiteral("line")).isNull())
                line << QStringLiteral("%1:%2").arg(m.value(QStringLiteral("line")).toInt()).arg(name);
        }
        line.sort();
        const QString st = QStringLiteral("king %1 (streak %2), playing %3, line [%4], %5")
                               .arg(lobby_.value(QStringLiteral("king")).toString())
                               .arg(lobby_.value(QStringLiteral("streak")).toInt())
                               .arg(who, line.join(QLatin1Char(' ')), lobby_.value(QStringLiteral("state")).toString());
        if (st != test_.lastKoth) {
            test_.lastKoth = st;
            applog::write(QStringLiteral("test: hill: ") + st);
            emit notice(QStringLiteral("test: hill: ") + st);
        }
        if (test_.rate >= 0 && canRate()) {
            const int score = test_.rate;
            QTimer::singleShot(800, this, [this, score] {
                if (canRate())
                    rate(score);
            });
        }
    }
    // the matches watched: the watching game's result must be the players' (spectate_end's)
    for (auto it = test_.serverResult.begin(); it != test_.serverResult.end();) {
        const QString match = it.key();
        const QString server = it.value();
        if (!server.endsWith(QLatin1String(" agreed")) && !server.endsWith(QLatin1String(" draw"))) {
            emit testFinished(false, QStringLiteral("watched match %1 ended %2").arg(match, server));
            test_.done = true;
            return;
        }
        if (!test_.gameResult.contains(match)) {
            ++it;
            continue;
        }
        const QString game = test_.gameResult.take(match);
        if (!server.startsWith(game + QLatin1Char(' '))) {
            emit testFinished(false, QStringLiteral("watched match %1: the watching game's result %2, the players' %3")
                                         .arg(match, game, server));
            test_.done = true;
            return;
        }
        test_.watched++;
        applog::write(QStringLiteral("test: watched match %1 to its end: %2, as the players had it").arg(match, game));
        emit notice(QStringLiteral("test: watched %1: %2").arg(match, game));
        it = test_.serverResult.erase(it);
    }
    testMaybeDone();
}

// a lobby test is done once it played its matches and watched its own
void OnlineHub::testMaybeDone()
{
    if (!test_.on || test_.done || test_.lobby.isEmpty())
        return;
    const int toPlay = test_.lobby == QLatin1String("watch") ? 0 : test_.matches;
    if (test_.played < toPlay || test_.watched < test_.watchMatches)
        return;
    test_.done = true;
    QTimer::singleShot(8000, this, [this] {  // after the match's end has played and the game parked
        leaveLobby();
        emit testFinished(true, QStringLiteral("lobby: %1 match(es) played, %2 watched (%3 checkpoints matched)")
                                    .arg(test_.played).arg(test_.watched).arg(test_.checks));
    });
}

void OnlineHub::setTestWatch(int watchMatches, int watchAfter, bool koth, int rate)
{
    test_.watchMatches = qMax(0, watchMatches);
    test_.watchAfter = qMax(0, watchAfter);
    test_.koth = koth;
    test_.rate = rate;
}

// PLAYERS ONLINE and invite tests (setTestExtras): what to do on each news from the room, or the lobby just made
void OnlineHub::testPlayersStep()
{
    if (!test_.on)
        return;
    if (!test_.invite.isEmpty() && !test_.inviteSent && !lobby_.isEmpty()) {
        // the server takes the invite once that player is free in the lobby's game: asked again until it does
        invite(test_.invite);
        QTimer::singleShot(2500, this, [this] { testPlayersStep(); });
        return;
    }
    if (test_.players.isEmpty())
        return;
    const QString me = account();
    QString other;
    for (const QVariant& v : players_.value(QStringLiteral("players")).toList()) {
        const QVariantMap p = v.toMap();
        if (p.value(QStringLiteral("name")).toString() != me) {
            other = p.value(QStringLiteral("name")).toString() + QLatin1Char(' ') + p.value(QStringLiteral("status")).toString();
            break;
        }
    }
    if (!other.isEmpty() && !test_.sawOther) {
        test_.sawOther = true;
        applog::write(QStringLiteral("test: listed with %1").arg(other));
        emit notice(QStringLiteral("test: sees %1").arg(other));
    }
    if (test_.sawOther && !test_.say.isEmpty() && !test_.said) {
        test_.said = true;
        sayToPlayers(test_.say);
    }
    if (!test_.expect.isEmpty() && !test_.gotLine) {
        for (const QVariant& v : playersChat_) {
            const QVariantMap c = v.toMap();
            if (c.value(QStringLiteral("from")).toString() != me &&
                c.value(QStringLiteral("text")).toString().contains(test_.expect)) {
                test_.gotLine = true;
                emit notice(QStringLiteral("test: heard %1").arg(c.value(QStringLiteral("from")).toString()));
            }
        }
    }
    if (test_.sawOther && (test_.expect.isEmpty() || test_.gotLine) && (test_.say.isEmpty() || test_.said)) {
        // said and heard: a moment for the other end to hear this player's line before leaving
        test_.players.clear();
        QTimer::singleShot(6000, this, [this] {
            emit testFinished(true, QStringLiteral("players: saw another player listed, chat both ways"));
        });
    }
}

void OnlineHub::setTestExtras(const QString& players, const QString& say, const QString& expect, const QString& invite,
                              const QString& invited, bool noPlay)
{
    test_.players = players;
    test_.say = say;
    test_.expect = expect;
    test_.invite = invite;
    test_.invited = invited;
    test_.noPlay = noPlay;
}

void OnlineHub::setTournamentTest(const QString& role, int size, bool isDouble, int startAt, int expectPlace,
                                  const QString& codeFile, bool watch)
{
    TournamentHub::Test t;
    t.watch = watch;
    test_.tourWatch = watch;
    t.on = !role.isEmpty();
    t.role = role;
    t.size = size == 16 ? 16 : 8;
    t.isDouble = isDouble;
    t.startAt = startAt;
    t.expectPlace = expectPlace;
    t.codeFile = codeFile;
    tour_->setTest(t);
}

void OnlineHub::runTest(const QString& name, const QString& password, const QString& game, bool ranked, int matches,
                        const QString& lobby, const QString& mode, const QString& codeFile)
{
    test_.on = true;
    test_.name = name;
    test_.password = password;
    test_.game = game;
    test_.ranked = ranked;
    test_.matches = qMax(1, matches);
    test_.lobby = lobby;
    test_.mode = mode.isEmpty() ? QStringLiteral("kombat") : mode;
    test_.codeFile = codeFile;
    tour_->setTestGame(game);
    applog::write(QStringLiteral("test: %1 searches %2 %3, %4 match(es)")
                      .arg(name, ranked ? QStringLiteral("ranked") : QStringLiteral("kasual"), game)
                      .arg(test_.matches));
    signIn(name, password, true);  // remembered: the test's data folder then opens signed in (screenshots)
}
