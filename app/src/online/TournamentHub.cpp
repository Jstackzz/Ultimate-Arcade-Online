#include "TournamentHub.h"

#include "AppPaths.h"
#include "MatchController.h"
#include "ServerClient.h"

#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QRandomGenerator>

namespace {
qint64 Now() { return QDateTime::currentMSecsSinceEpoch(); }
QString Str(const QJsonObject& o, const char* key) { return o.value(QLatin1String(key)).toString(); }
const QString kMe = QStringLiteral("me");

int minPlayers(const QVariantMap& t)
{
    const int n = t.value(QStringLiteral("min_players")).toInt();
    return n > 0 ? n : 4;
}

// a name for a slot of a bracket match: null (not known yet), "" (a bye) or a player
QString SlotText(const QJsonValue& v)
{
    if (v.isNull() || v.isUndefined())
        return QStringLiteral("...");
    const QString s = v.toString();
    return s.isEmpty() ? QStringLiteral("BYE") : s;
}
bool IsBye(const QJsonValue& v) { return v.isString() && v.toString().isEmpty(); }
}  // namespace

TournamentHub::TournamentHub(ServerClient* server, MatchController* match, QObject* parent)
    : QObject(parent), server_(server), match_(match)
{
    clock_.setInterval(1000);
    connect(&clock_, &QTimer::timeout, this, [this] {
        ticks_++;
        emit tick();
        if (readyWhenFree_ && !match_->inMatch()) {  // the watch READY ended has parked: the ready goes now
            readyWhenFree_ = false;
            if (canReady() && !matchReady())
                setReady(true);
        }
        if (test_.on)
            testStep();
    });
    clock_.start();
}

bool TournamentHub::available() const { return server_->serverHas(QStringLiteral("tournament")); }

QString TournamentHub::placeText(int n)
{
    const int ten = n % 100;
    const char* end = (ten >= 11 && ten <= 13) ? "th" : n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" : n % 10 == 3 ? "rd" : "th";
    return QString::number(n) + QLatin1String(end);
}

// ------------------------------------------------------------------------------------------------- the state

QVariantMap TournamentHub::me() const
{
    const QString name = server_->accountName();
    for (const QVariant& v : current_.value(QStringLiteral("members")).toList())
        if (v.toMap().value(QStringLiteral("name")).toString() == name)
            return v.toMap();
    return {};
}

QVariantMap TournamentHub::myMatch() const
{
    const QString id = me().value(QStringLiteral("match")).toString();
    if (id.isEmpty())
        return {};
    for (const QVariant& r : rounds_)
        for (const QVariant& m : r.toMap().value(QStringLiteral("matches")).toList())
            if (m.toMap().value(QStringLiteral("id")).toString() == id)
                return m.toMap();
    return {};
}

bool TournamentHub::isHost() const
{
    return !current_.isEmpty() && current_.value(QStringLiteral("host")).toString() == server_->accountName();
}

QString TournamentHub::password() const { return isHost() ? password_ : QString(); }

QVariantList TournamentHub::results() const
{
    QVariantList out;
    const QString name = server_->accountName();
    for (const QVariant& v : current_.value(QStringLiteral("results")).toList()) {
        QVariantMap r = v.toMap();
        r.insert(kMe, r.value(QStringLiteral("name")).toString() == name);
        out.append(r);
    }
    return out;
}

QString TournamentHub::champion() const
{
    for (const QVariant& v : current_.value(QStringLiteral("results")).toList())
        if (v.toMap().value(QStringLiteral("place")).toInt() == 1)
            return v.toMap().value(QStringLiteral("name")).toString();
    return {};
}

bool TournamentHub::canStart() const
{
    return isHost() && current_.value(QStringLiteral("state")).toString() == QLatin1String("open") &&
           current_.value(QStringLiteral("members")).toList().size() >= minPlayers(current_);
}

bool TournamentHub::canReady() const
{
    return current_.value(QStringLiteral("state")).toString() == QLatin1String("running") &&
           myMatch().value(QStringLiteral("state")).toString() == QLatin1String("ready") && !match_->inMatch();
}

bool TournamentHub::matchReady() const
{
    return myMatch().value(QStringLiteral("state")).toString() == QLatin1String("ready") &&
           me().value(QStringLiteral("ready")).toBool();
}

int TournamentHub::secondsLeft(double until) const
{
    if (until <= 0)
        return -1;
    return int(qMax<qint64>(0, (qint64(until) - Now() + 999) / 1000));
}

qint64 TournamentHub::untilOf(const QJsonValue& seconds) const
{
    return seconds.isDouble() ? currentAt_ + qint64(seconds.toDouble() * 1000.0) : 0;
}

QVariantList TournamentHub::playingMatches() const
{
    QVariantList out;
    if (!myMatch().isEmpty() || current_.value(QStringLiteral("state")).toString() != QLatin1String("running"))
        return out;  // a player with a match of their own has it to play
    for (const QVariant& r : rounds_)
        for (const QVariant& m : r.toMap().value(QStringLiteral("matches")).toList())
            if (m.toMap().value(QStringLiteral("live")).toBool())
                out.append(m);
    return out;
}

// What the room says now (MK3D's MenuBridge::tournamentText, with the player's own state)
QString TournamentHub::statusText() const
{
    if (current_.isEmpty())
        return {};
    const QString state = current_.value(QStringLiteral("state")).toString(), mine = server_->accountName();
    const QVariantMap self = me();
    const int players = current_.value(QStringLiteral("members")).toList().size();
    const int size = current_.value(QStringLiteral("size")).toInt();
    if (state == QLatin1String("open")) {
        const int need = minPlayers(current_);
        if (isHost() && players >= need)
            return tr("%1 of %2 players. It starts when full, or when you start it.").arg(players).arg(size);
        if (isHost())
            return tr("%1 of %2 players. Start it with %3 or more, or wait until it is full.").arg(players).arg(size).arg(need);
        return tr("%1 of %2 players. It starts when full, or when the host starts it.").arg(players).arg(size);
    }
    if (state == QLatin1String("done")) {
        const QString winner = champion();
        const int placed = self.value(QStringLiteral("place")).toInt();
        if (winner == mine)
            return tr("You won the tournament!");
        const QString first = winner.isEmpty() ? tr("The tournament is over.") : tr("%1 won the tournament.").arg(winner);
        return placed > 0 ? tr("%1 You placed %2.").arg(first, placeText(placed)) : first;
    }
    const QVariantMap m = myMatch();
    if (m.isEmpty()) {
        if (self.value(QStringLiteral("eliminated")).toBool() || self.value(QStringLiteral("out")).toBool())
            return lastResultText_.isEmpty() ? tr("You are out of the tournament. Watch the rest, or leave.")
                                             : tr("%1 You are out. Watch the rest, or leave.").arg(lastResultText_);
        return lastResultText_.isEmpty() ? tr("Waiting for your next opponent.")
                                         : tr("%1 Waiting for your next opponent.").arg(lastResultText_);
    }
    const QString a = m.value(QStringLiteral("a")).toString();
    const QString opp = a == mine ? m.value(QStringLiteral("b")).toString() : a;
    if (m.value(QStringLiteral("state")).toString() == QLatin1String("playing"))
        return tr("Your match against %1 is on.").arg(opp);
    const int starts = secondsLeft(m.value(QStringLiteral("startsUntil")).toDouble());
    if (starts >= 0)
        return tr("Both ready: your match against %1 starts in %2 s.").arg(opp).arg(starts);
    if (match_->inMatch())
        return tr("Your game is still showing the last match: ready up when it is back.");
    const int left = qMax(0, secondsLeft(m.value(QStringLiteral("readyUntil")).toDouble()));
    if (self.value(QStringLiteral("ready")).toBool())
        return tr("You are ready. Waiting for %1 (%2 s).").arg(opp).arg(left);
    return tr("You play %1: press READY within %2 s, or you forfeit.").arg(opp).arg(left);
}

// ----------------------------------------------------------------------------------------- state from the server

void TournamentHub::forget()
{
    readyWhenFree_ = false;
    current_.clear();
    json_ = QJsonObject();
    rounds_.clear();
    players_.clear();
    chat_.clear();
    password_.clear();
    lastResultText_.clear();
    emit chatChanged();
    emit currentChanged();
    emit tick();
}

void TournamentHub::reset()
{
    // the connection went: the server keeps the place for a minute and sends the tournament again at the next login
    if (!current_.isEmpty())
        forget();
}

void TournamentHub::addChat(const QJsonObject& c)
{
    chat_.append(QVariantMap{{"from", Str(c, "from")}, {"text", Str(c, "text")}});
    while (chat_.size() > 40)
        chat_.removeFirst();
}

void TournamentHub::adopt(const QJsonObject& t)
{
    const QString id = Str(t, "id");
    const bool fresh = id != current_.value(QStringLiteral("id")).toString();
    const QJsonObject before = fresh ? QJsonObject() : json_;
    if (fresh) {
        current_.clear();
        chat_.clear();
        lastResultText_.clear();
        password_ = Str(t, "host") == server_->accountName() ? pendingPassword_ : QString();
        pendingPassword_.clear();
        for (const QJsonValue& c : t.value(QStringLiteral("chat")).toArray())
            addChat(c.toObject());
        emit chatChanged();
    }
    currentAt_ = Now();
    current_ = t.toVariantMap();
    json_ = t;  // JSON null stays null for the bracket's slots: the model below reads the JSON itself
    rebuild();
    announceChanges(before);
    emit currentChanged();
    emit tick();
    if (test_.on)
        testStep();
}

// what changed for this player since the last state: told in a toast (the room's own lines say the rest)
void TournamentHub::announceChanges(const QJsonObject& was)
{
    const QString mine = server_->accountName();
    const QJsonObject now = json_;
    QHash<QString, QJsonObject> old;
    for (const QJsonValue& v : was.value(QStringLiteral("matches")).toArray())
        old.insert(Str(v.toObject(), "id"), v.toObject());
    for (const QJsonValue& v : now.value(QStringLiteral("matches")).toArray()) {
        const QJsonObject m = v.toObject();
        const QString a = Str(m, "a"), b = Str(m, "b"), state = Str(m, "state");
        if (a != mine && b != mine)
            continue;
        const QString prev = Str(old.value(Str(m, "id")), "state");
        if (state == prev || old.isEmpty())
            continue;
        const QString opp = a == mine ? b : a;
        if (state == QLatin1String("ready") && !opp.isEmpty()) {
            emit notice(tr("Your match against %1 is ready: press READY.").arg(opp));
        } else if (state == QLatin1String("done") && !opp.isEmpty()) {
            const QString winner = Str(m, "winner"), how = Str(m, "how");
            const QJsonArray sc = m.value(QStringLiteral("score")).toArray();
            const bool won = winner == mine;
            QString text;
            if (how == QLatin1String("played") && sc.size() == 2) {
                const int hi = qMax(sc.at(0).toInt(), sc.at(1).toInt()), lo = qMin(sc.at(0).toInt(), sc.at(1).toInt());
                text = won ? tr("You beat %1 %2-%3.").arg(opp).arg(hi).arg(lo) : tr("%1 beat you %2-%3.").arg(opp).arg(hi).arg(lo);
            } else if (how == QLatin1String("forfeit")) {
                text = won ? tr("%1 forfeited: you go on.").arg(opp) : tr("You forfeited your match against %1.").arg(opp);
            } else {
                continue;
            }
            lastResultText_ = text;
            emit notice(text);
        }
    }
}

// the model the screens draw: the bracket in rounds, the players with how each stands
void TournamentHub::rebuild()
{
    const QJsonObject t = json_;
    const QString mine = server_->accountName(), state = Str(t, "state");
    const QString myNode = [&] {
        for (const QJsonValue& v : t.value(QStringLiteral("members")).toArray())
            if (Str(v.toObject(), "name") == mine)
                return Str(v.toObject(), "match");
        return QString();
    }();

    rounds_.clear();
    QString key;
    QVariantMap round;
    QVariantList matches;
    const auto flush = [&] {
        if (!matches.isEmpty()) {
            round.insert(QStringLiteral("matches"), matches);
            rounds_.append(round);
        }
        matches.clear();
    };
    for (const QJsonValue& v : t.value(QStringLiteral("matches")).toArray()) {
        const QJsonObject m = v.toObject();
        const QString k = Str(m, "bracket") + QLatin1Char('|') + Str(m, "round_name");
        if (k != key) {
            flush();
            key = k;
            round = {{"name", Str(m, "round_name")}, {"bracket", Str(m, "bracket")}};
        }
        const QString st = Str(m, "state");
        const QJsonValue a = m.value(QStringLiteral("a")), b = m.value(QStringLiteral("b"));
        const QJsonArray score = m.value(QStringLiteral("score")).toArray();
        const QJsonArray ready = m.value(QStringLiteral("ready")).toArray();
        QVariantMap e;
        e.insert(QStringLiteral("id"), Str(m, "id"));
        e.insert(QStringLiteral("a"), a.toString());
        e.insert(QStringLiteral("b"), b.toString());
        e.insert(QStringLiteral("aText"), SlotText(a));
        e.insert(QStringLiteral("bText"), SlotText(b));
        e.insert(QStringLiteral("aBye"), IsBye(a));
        e.insert(QStringLiteral("bBye"), IsBye(b));
        e.insert(QStringLiteral("state"), st);
        e.insert(QStringLiteral("how"), Str(m, "how"));
        e.insert(QStringLiteral("winner"), Str(m, "winner"));
        e.insert(QStringLiteral("scoreA"), score.size() == 2 ? score.at(0).toInt() : -1);
        e.insert(QStringLiteral("scoreB"), score.size() == 2 ? score.at(1).toInt() : -1);
        e.insert(QStringLiteral("readyA"), ready.size() == 2 && ready.at(0).toBool());
        e.insert(QStringLiteral("readyB"), ready.size() == 2 && ready.at(1).toBool());
        e.insert(QStringLiteral("readyUntil"), double(untilOf(m.value(QStringLiteral("ready_in")))));
        e.insert(QStringLiteral("startsUntil"), double(untilOf(m.value(QStringLiteral("starts_in")))));
        e.insert(QStringLiteral("mine"), !myNode.isEmpty() && Str(m, "id") == myNode);
        e.insert(QStringLiteral("live"), st == QLatin1String("playing") && !Str(m, "match").isEmpty());
        // a walkover past a bye, or a match that is not played at all, is not drawn (its slot in the column stays)
        e.insert(QStringLiteral("hidden"), st == QLatin1String("skipped") || (IsBye(a) && IsBye(b)));
        matches.append(e);
    }
    flush();

    players_.clear();
    const QJsonArray matchList = t.value(QStringLiteral("matches")).toArray();
    for (const QJsonValue& v : t.value(QStringLiteral("members")).toArray()) {
        const QJsonObject m = v.toObject();
        const int n = m.value(QStringLiteral("place")).toInt();
        const bool here = m.value(QStringLiteral("here")).toBool();
        QString status, tone = QStringLiteral("dim");
        if (n > 0) {
            status = tr("%1 PLACE").arg(placeText(n).toUpper());
            tone = n == 1 ? QStringLiteral("gold") : QStringLiteral("text");
        } else if (m.value(QStringLiteral("out")).toBool()) {
            status = tr("LEFT");
            tone = QStringLiteral("bad");
        } else if (m.value(QStringLiteral("eliminated")).toBool()) {
            status = tr("OUT");
        } else if (!here) {
            status = tr("AWAY");
            tone = QStringLiteral("bad");
        } else if (state == QLatin1String("open")) {
            status = m.value(QStringLiteral("host")).toBool() ? tr("CREATOR") : tr("JOINED");
            tone = QStringLiteral("good");
        } else if (!Str(m, "match").isEmpty()) {
            bool playing = false;
            for (const QJsonValue& mv : matchList)
                if (Str(mv.toObject(), "id") == Str(m, "match"))
                    playing = Str(mv.toObject(), "state") == QLatin1String("playing");
            status = playing ? tr("PLAYING") : m.value(QStringLiteral("ready")).toBool() ? tr("READY") : tr("NOT READY");
            tone = playing ? QStringLiteral("bad") : m.value(QStringLiteral("ready")).toBool() ? QStringLiteral("good") : QStringLiteral("gold");
        } else {
            status = tr("WAITING");
        }
        const QJsonValue ping = m.value(QStringLiteral("ping"));
        players_.append(QVariantMap{{"name", Str(m, "name")},
                                    {"title", Str(m, "title")},
                                    {"status", status},
                                    {"tone", tone},
                                    {"ping", ping.isDouble() ? ping.toInt() : -1},
                                    {"host", m.value(QStringLiteral("host")).toBool()},
                                    {"me", Str(m, "name") == mine}});
    }
}

// ---------------------------------------------------------------------------------------------- the server's messages

bool TournamentHub::handleMessage(const QJsonObject& msg)
{
    const QString type = Str(msg, "type");
    if (type == QLatin1String("tournaments")) {
        list_ = msg.value(QStringLiteral("tournaments")).toArray().toVariantList();
        emit listChanged();
        if (test_.on)
            testStep();
    } else if (type == QLatin1String("tournament")) {
        adopt(msg.value(QStringLiteral("tournament")).toObject());
    } else if (type == QLatin1String("tournament_left")) {
        if (!current_.isEmpty() && msg.contains(QStringLiteral("tournament")) &&
            Str(msg, "tournament") != current_.value(QStringLiteral("id")).toString())
            return true;
        const bool closed = Str(msg, "reason") == QLatin1String("closed");
        forget();
        match_->closeGameWhenIdle();  // the player's game stays up for what comes next; a match under way ends for them
        if (closed)
            emit notice(tr("The tournament has closed."));
        if (test_.on && !testDone_)
            testFail(closed ? QStringLiteral("the tournament closed") : QStringLiteral("left the tournament"));
    } else if (type == QLatin1String("tournament_chat")) {
        if (Str(msg, "tournament") == current_.value(QStringLiteral("id")).toString()) {
            addChat(msg);
            emit chatChanged();
        }
    } else if (type == QLatin1String("tournament_watching")) {
        // the server's yes to a WATCH: the feed follows as "spectate" (MatchController plays it)
    } else if (type == QLatin1String("error") && Str(msg, "re").startsWith(QLatin1String("tournament_")) &&
               Str(msg, "re") != QLatin1String("tournament_watch")) {  // a refused WATCH is OnlineHub's
        const QString code = Str(msg, "code"), re = Str(msg, "re");
        if (code == QLatin1String("not_in_tournament")) {
            if (!current_.isEmpty())
                forget();
        } else {
            pendingPassword_.clear();
            QString text = Str(msg, "message");
            if (code == QLatin1String("update_needed"))
                text = tr("Update Ultimate Arcade Online to play in tournaments.");
            else if (code == QLatin1String("slow_down"))
                text = tr("Slow down: wait a moment between lines.");
            else if (text.isEmpty())
                text = code;
            emit notice(text);
            if (test_.on && re != QLatin1String("tournament_ready") && re != QLatin1String("tournament_list") &&
                !(re == QLatin1String("tournament_quick") && code == QLatin1String("no_tournament")) &&
                !(re == QLatin1String("tournament_join") && code == QLatin1String("no_such_tournament")) &&
                !testDone_)
                testFail(re + QStringLiteral(": ") + code);
        }
    } else {
        return false;
    }
    return true;
}

// -------------------------------------------------------------------------------------------------------- the asks

void TournamentHub::send(QJsonObject msg)
{
    if (server_->send(std::move(msg)) < 0)
        emit notice(tr("Not connected to the server."));
}

QJsonObject TournamentHub::connection(QJsonObject msg) const
{
    msg.insert(QStringLiteral("link"), server_->linkType());
    if (match_->serverRttMs() >= 0)
        msg.insert(QStringLiteral("server_rtt"), match_->serverRttMs());
    return msg;
}

// why this player cannot join or make a tournament now ("" free). The server says it too (`busy`); this is first
QString TournamentHub::busyWhy() const
{
    if (!server_->isLoggedIn())
        return tr("Sign in first.");
    if (!current_.isEmpty())
        return tr("You are in a tournament: leave it first.");
    if (match_->inMatch())
        return tr("Your match is still on.");
    if (busy_)
        return busy_();
    return {};
}

void TournamentHub::refresh(const QString& game)
{
    listGame_ = game;
    if (server_->isLoggedIn() && available() && current_.isEmpty())
        send({{QStringLiteral("type"), QStringLiteral("tournament_list")}, {QStringLiteral("game"), game}});
}

int TournamentHub::openCount(const QString& game) const
{
    int n = 0;
    for (const QVariant& v : list_) {
        const QVariantMap t = v.toMap();
        if (t.value(QStringLiteral("game")).toString() == game && t.value(QStringLiteral("state")).toString() == QLatin1String("open") &&
            t.value(QStringLiteral("players")).toInt() < t.value(QStringLiteral("size")).toInt())
            n++;
    }
    return n;
}

void TournamentHub::create(const QString& game, int size, bool doubleElimination, bool isPrivate)
{
    const QString why = busyWhy();
    if (!why.isEmpty()) {
        emit notice(why);
        return;
    }
    if (match_->series().size())
        match_->seriesReady(false);
    // a private one: a password made up here, which the room shows to its creator to give out
    pendingPassword_ = isPrivate ? QString::number(1000 + QRandomGenerator::global()->bounded(9000)) : QString();
    send(connection({{QStringLiteral("type"), QStringLiteral("tournament_create")},
                     {QStringLiteral("game"), game},
                     {QStringLiteral("name"), tr("%1's tournament").arg(server_->accountName())},
                     {QStringLiteral("size"), size == 16 ? 16 : 8},
                     {QStringLiteral("double"), doubleElimination},
                     {QStringLiteral("rounds"), 3},  // the server only passes it on: the arcade games play to 2 wins
                     {QStringLiteral("password"), pendingPassword_}}));
}

void TournamentHub::join(const QString& code, const QString& password)
{
    const QString why = busyWhy();
    if (!why.isEmpty()) {
        emit notice(why);
        return;
    }
    const QString c = code.trimmed().toUpper();
    if (c.size() != 5) {
        emit notice(tr("Tournament codes have 5 characters."));
        return;
    }
    if (match_->series().size())
        match_->seriesReady(false);
    send(connection({{QStringLiteral("type"), QStringLiteral("tournament_join")},
                     {QStringLiteral("tournament"), c},
                     {QStringLiteral("password"), password.left(64)}}));
}

void TournamentHub::quick(const QString& game)
{
    const QString why = busyWhy();
    if (!why.isEmpty()) {
        emit notice(why);
        return;
    }
    if (match_->series().size())
        match_->seriesReady(false);
    send(connection({{QStringLiteral("type"), QStringLiteral("tournament_quick")}, {QStringLiteral("game"), game}}));
}

void TournamentHub::setReady(bool ready)
{
    if (current_.isEmpty())
        return;
    if (!ready) {
        send({{QStringLiteral("type"), QStringLiteral("tournament_ready")}, {QStringLiteral("ready"), false}});
        return;
    }
    if (readyWhenFree_)
        return;  // already on its way, once the watch it ended has parked
    if (match_->phase() == MatchController::Phase::Watching) {
        // watching another bracket match: READY ends it (as the server would once this match starts) and goes when
        // the game is back at its hold point (the clock above)
        readyWhenFree_ = true;
        emit notice(tr("Stopped watching: your match is next."));
        emit stopWatchRequested();
        return;
    }
    if (match_->inMatch()) {
        emit notice(tr("Your game is still showing the last match."));
        return;
    }
    QString err;
    if (!match_->prepareGame(current_.value(QStringLiteral("game")).toString(), &err)) {
        emit notice(err);
        return;
    }
    send(connection({{QStringLiteral("type"), QStringLiteral("tournament_ready")},
                     {QStringLiteral("ready"), true},
                     {QStringLiteral("delay"), cfg::inputDelay()},
                     {QStringLiteral("relay"), cfg::hideIp()},
                     {QStringLiteral("hide_always"), cfg::hideIpAlways()}}));
}

void TournamentHub::start() { send({{QStringLiteral("type"), QStringLiteral("tournament_start")}}); }
void TournamentHub::shuffle() { send({{QStringLiteral("type"), QStringLiteral("tournament_shuffle")}}); }

void TournamentHub::say(const QString& text)
{
    const QString t = text.simplified().left(200);
    if (!t.isEmpty() && !current_.isEmpty())
        send({{QStringLiteral("type"), QStringLiteral("tournament_chat")}, {QStringLiteral("text"), t}});
}

void TournamentHub::leave()
{
    if (current_.isEmpty())
        return;
    if (!server_->isLoggedIn()) {
        forget();
        return;
    }
    send({{QStringLiteral("type"), QStringLiteral("tournament_leave")}});
}

// WATCH on a bracket match (`node` is its id in the bracket, as "W1.2"): OnlineHub::watchMatch loads the game and sends
// `tournament_watch`, and the match's feed then comes as a lobby's does (spectate, docs/PROTOCOL.md 1.15)
void TournamentHub::watchMatch(const QString& node)
{
    if (node.isEmpty() || current_.isEmpty())
        return;
    emit watchRequested(current_.value(QStringLiteral("game")).toString(), node);
}

// ------------------------------------------------------------------------------------------------------------ tests

bool TournamentHub::testSignedIn()
{
    if (!test_.on || test_.role.isEmpty())
        return false;
    if (testTried_)
        return true;  // signed in again after a lost connection: the place was kept, the server sends the state
    testTried_ = true;
    if (test_.role == QLatin1String("host")) {
        QTimer::singleShot(500, this, [this] {
            emit notice(QStringLiteral("test: makes a tournament of %1").arg(test_.size));
            create(test_.game, test_.size, test_.isDouble, false);
        });
    } else if (test_.role == QLatin1String("quick")) {
        QTimer::singleShot(500, this, [this] { quick(test_.game); });
    }  // "join": testStep reads the code the host writes
    return true;
}

void TournamentHub::testFail(const QString& why)
{
    if (testDone_)
        return;
    testDone_ = true;
    emit testFinished(false, QStringLiteral("tournament: ") + why);
}

// what a test does on each news (and every second): joins, starts it, says ready, ends once it is over
void TournamentHub::testStep()
{
    if (!test_.on || test_.role.isEmpty() || testDone_ || !server_->isLoggedIn())
        return;
    const QString state = current_.value(QStringLiteral("state")).toString();
    if (current_.isEmpty()) {
        const qint64 now = Now();
        if (test_.role == QLatin1String("join") && !test_.codeFile.isEmpty() && now - testReadyAt_ > 900) {
            testReadyAt_ = now;
            QFile f(test_.codeFile);
            const QString code = f.open(QIODevice::ReadOnly) ? QString::fromLatin1(f.readAll()).trimmed() : QString();
            if (code.size() == 5) {
                emit notice(QStringLiteral("test: joins ") + code);
                join(code);
            }
        } else if (test_.role == QLatin1String("quick") && testTried_ && now - testReadyAt_ > 1500) {
            testReadyAt_ = now;  // no open tournament yet: the host is still making it
            quick(test_.game);
        }
        return;
    }
    const QString id = current_.value(QStringLiteral("id")).toString();
    if (test_.role == QLatin1String("host") && !test_.codeFile.isEmpty() && !testShared_) {
        QFile f(test_.codeFile);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(id.toLatin1());
            testShared_ = true;
        }
    }
    const int players = current_.value(QStringLiteral("members")).toList().size();
    if (state == QLatin1String("open")) {
        if (test_.role == QLatin1String("host") && test_.startAt > 0 && players >= test_.startAt && !testStarted_) {
            testStarted_ = true;
            QTimer::singleShot(1500, this, [this] {  // a moment for the others to be seen in the room
                emit notice(QStringLiteral("test: starts the tournament"));
                start();
            });
        }
        return;
    }
    if (state == QLatin1String("running")) {
        if (canReady() && !matchReady()) {
            const qint64 now = Now();
            if (now - testReadyAt_ > 1200) {  // as a player's press: a moment after the match is up
                testReadyAt_ = now;
                emit notice(QStringLiteral("test: ready for %1").arg(myMatch().value(QStringLiteral("id")).toString()));
                setReady(true);
            }
        }
        // tourwatch=1: with no match of its own and nothing watched now, it asks to watch a match being played, the
        // next one each try, a few seconds apart (the server turns away a bot's match, which has no feed, and one
        // whose games have not started yet). OnlineHub's test counts each watch that ends as the players' did, with
        // no checkpoint out of step; READY on its own match ends a watch, as a player's would.
        if (test_.watch && myMatch().isEmpty() && match_->phase() == MatchController::Phase::Idle &&
            Now() >= testWatchRetryAt_ && testWatchTries_ < 60) {
            const QVariantList live = playingMatches();
            if (!live.isEmpty()) {
                const QString node = live.at(testWatchTries_ % live.size()).toMap().value(QStringLiteral("id")).toString();
                ++testWatchTries_;
                testWatchRetryAt_ = Now() + 4000;
                emit notice(QStringLiteral("test: watches ") + node);
                watchMatch(node);
            }
        }
        return;
    }
    if (state == QLatin1String("done")) {
        testDone_ = true;
        QStringList lines;
        int mine = 0;
        for (const QVariant& v : results()) {
            const QVariantMap r = v.toMap();
            lines << QStringLiteral("%1 %2").arg(r.value(QStringLiteral("place")).toInt()).arg(r.value(QStringLiteral("name")).toString());
            if (r.value(QStringLiteral("me")).toBool())
                mine = r.value(QStringLiteral("place")).toInt();
        }
        const QString text = lines.join(QStringLiteral(", "));
        for (const QVariant& r : rounds_)  // the whole bracket as this copy has it (tools/py/arcade_tourbots.py checks it)
            for (const QVariant& v : r.toMap().value(QStringLiteral("matches")).toList()) {
                const QVariantMap m = v.toMap();
                emit notice(QStringLiteral("test: match %1 a=%2 b=%3 winner=%4 score=%5-%6 how=%7")
                                .arg(m.value(QStringLiteral("id")).toString(), m.value(QStringLiteral("a")).toString(),
                                     m.value(QStringLiteral("b")).toString(), m.value(QStringLiteral("winner")).toString())
                                .arg(m.value(QStringLiteral("scoreA")).toInt())
                                .arg(m.value(QStringLiteral("scoreB")).toInt())
                                .arg(m.value(QStringLiteral("how")).toString().isEmpty() ? QStringLiteral("none")
                                                                                          : m.value(QStringLiteral("how")).toString()));
            }
        emit notice(QStringLiteral("test: results %1").arg(text));
        applog::write(QStringLiteral("test: tournament %1 done: %2").arg(id, text));
        if (test_.expectPlace > 0 && mine != test_.expectPlace)
            emit testFinished(false, QStringLiteral("tournament done, placed %1 where %2 was expected: %3").arg(mine).arg(test_.expectPlace).arg(text));
        else
            emit testFinished(true, QStringLiteral("tournament done, placed %1: %2").arg(mine).arg(text));
    }
}
