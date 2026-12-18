#include "LinkHandle.h"

#include "../GameSession.h"
#include "../online/AppPaths.h"
#include "../online/ArcadeFeed.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QHash>
#include <QHostAddress>
#include <QPointer>
#include <QStringList>
#include <QTcpSocket>
#include <QTimer>

#include <algorithm>

namespace {
// what a player's feed keeps to send again after a reconnection (a long match's is a few hundred KB)
constexpr qsizetype kMaxFeedKept = qsizetype(8) << 20;
}

LinkHandle::LinkHandle(GameSession* session, const QString& gameId, const QString& sessionDir, QObject* parent)
    : QObject(parent), session_(session), gameId_(gameId), sessionDir_(sessionDir)
{
    // a feed connection that dropped (or was not taken yet) tries again every half second, as a game process does
    feedRetry_.setSingleShot(true);
    feedRetry_.setInterval(500);
    connect(&feedRetry_, &QTimer::timeout, this, &LinkHandle::connectFeed);
}

LinkHandle::~LinkHandle()
{
    if (session_ && link_)
        session_->dropLink(link_);
    closeFeed(true);  // the game's last packets (written as it stopped) go out first
}

void LinkHandle::start()
{
    QDir().mkpath(sessionDir_);
    if (session_) {
        connect(session_, &GameSession::linkStatus, this, &LinkHandle::onSessionStatus, Qt::UniqueConnection);
        connect(session_, &GameSession::linkFeed, this, &LinkHandle::onLinkFeed, Qt::UniqueConnection);
    }
    running_ = true;
    setStatus(QStringLiteral("booting"));
    setStatus(session_ ? QStringLiteral("ready") : QStringLiteral("error the game is not available"));
}

void LinkHandle::quit()
{
    if (!running_)
        return;
    if (session_ && link_)
        session_->dropLink(link_);
    link_ = 0;
    running_ = false;
    exitLater();  // the feed stays for the game's last packets (END), still on their way from its thread
}

void LinkHandle::exitLater()
{
    QTimer::singleShot(0, this, [this] { emit gone(); });
}

namespace {
QHash<QString, QString> ParseKeys(const QString& line)
{
    QHash<QString, QString> keys;
    const QStringList tokens = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (int i = 1; i < tokens.size(); i++) {
        const int eq = tokens[i].indexOf(QLatin1Char('='));
        if (eq > 0)
            keys.insert(tokens[i].left(eq), tokens[i].mid(eq + 1));
    }
    return keys;
}
}  // namespace

void LinkHandle::command(const QString& line)
{
    if (!running_ || !session_)
        return;
    const QString verb = line.section(QLatin1Char(' '), 0, 0);
    const QHash<QString, QString> keys = ParseKeys(line);
    applog::write(QStringLiteral("game %1: %2").arg(gameId_, line));
    if (verb == QLatin1String("start")) {
        // watch=1: a lobby match this player watches, from both players' feeds (feed=, FeedLink's Watcher)
        const bool watch = keys.value(QStringLiteral("watch")) == QLatin1String("1");
        const QString feedAt = keys.value(QStringLiteral("feed"));
        const QString match = keys.value(QStringLiteral("match"));
        if (link_ && match == linkMatch_)
            return;  // the match it already took (a start sent again)
        if (!isReady()) {
            setStatus(QStringLiteral("error not at the hold point"));
            return;
        }
        LinkStart s;
        s.set = keys.value(QStringLiteral("game"), gameId_);
        s.mode = keys.value(QStringLiteral("mode"), QStringLiteral("kombat"));
        s.side = keys.value(QStringLiteral("side")).toInt() == 2 ? 2 : 1;
        s.localPort = keys.value(QStringLiteral("local_port")).toInt();
        s.peer = keys.value(QStringLiteral("remote"));
        s.delay = keys.value(QStringLiteral("delay")).toInt();
        s.match = match;
        s.sessionDir = sessionDir_;
        s.p1Name = keys.value(QStringLiteral("p1_name"));
        s.p2Name = keys.value(QStringLiteral("p2_name"));
        bool seeded = false;
        const qint64 seed = keys.value(QStringLiteral("seed")).toLongLong(&seeded);
        s.seeded = seeded;
        s.seed = quint32(quint64(seed));
        s.watch = watch;
        s.feed = !feedAt.isEmpty();
        if (watch ? feedAt.isEmpty() : (s.localPort <= 0 || s.peer.isEmpty())) {
            setStatus(QStringLiteral("error bad command"));
            return;
        }
        closeFeed(true);  // the last match's, if it still had one
        linkMatch_ = match;
        link_ = session_->playLink(s);
        if (!feedAt.isEmpty() && (watch || s.mode != QLatin1String("sparring")))  // Online Practice: nobody watches
            openFeed(feedAt, watch, link_);
        setStatus(QStringLiteral("starting match=") + match);
    } else if (verb == QLatin1String("park")) {
        if (link_) {
            session_->parkLink(link_);  // "ready" comes back once the match's end has played
        } else {
            setStatus(QStringLiteral("ready"));
        }
    } else if (verb == QLatin1String("quit")) {
        quit();
    } else {
        setStatus(QStringLiteral("error bad command"));
    }
}

void LinkHandle::onSessionStatus(const QString& line, quint64 link)
{
    if (!running_ || link == 0 || link != link_)
        return;
    if (line == QLatin1String("error exited")) {
        // its player left the match (the pause menu): to the launcher, the game closed
        link_ = 0;
        setStatus(line);
        running_ = false;
        exitLater();
        return;
    }
    if (line == QLatin1String("ready")) {
        link_ = 0;  // parked: back at the hold point
        closeFeed(true);  // its game wrote the feed's last packets before this (the game thread's order)
    }
    setStatus(line);
}

// --- the spectator feed

void LinkHandle::openFeed(const QString& endpoint, bool watch, quint64 link)
{
    closeFeed(false);
    const int colon = endpoint.lastIndexOf(QLatin1Char(':'));
    const quint16 port = quint16(endpoint.mid(colon + 1).toUInt());
    if (colon <= 0 || port == 0) {
        applog::write(QStringLiteral("game %1: the feed's address %2 is not one").arg(gameId_, endpoint));
        return;
    }
    feedHost_ = endpoint.left(colon);
    feedPort_ = port;
    feedWatch_ = watch;
    feedLink_ = link;
    connectFeed();
}

void LinkHandle::connectFeed()
{
    if (feedLink_ == 0 || feedPort_ == 0)
        return;
    if (feed_) {
        feed_->disconnect(this);
        feed_->abort();
        feed_->deleteLater();
    }
    auto* s = new QTcpSocket(this);
    feed_ = s;
    feedIn_.clear();  // a new connection starts with a whole packet (FeedLink sends a spectator everything again)
    connect(s, &QTcpSocket::connected, this, [this, s] {
        if (s != feed_)
            return;
        s->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        if (!feedWatch_ && !feedAll_.isEmpty())
            s->write(feedAll_);  // all of it again: FeedLink dropped any part of a packet, and repeats do no harm
    });
    connect(s, &QTcpSocket::readyRead, this, &LinkHandle::onFeedReadable);
    auto retry = [this, s] {
        if (s == feed_ && feedLink_ != 0 && !feedRetry_.isActive())
            feedRetry_.start();
    };
    connect(s, &QTcpSocket::disconnected, this, retry);
    connect(s, &QTcpSocket::errorOccurred, this, retry);
    s->connectToHost(QHostAddress(feedHost_), feedPort_);
}

void LinkHandle::closeFeed(bool graceful)
{
    feedRetry_.stop();
    feedLink_ = 0;
    feedAll_.clear();
    feedIn_.clear();
    if (!feed_)
        return;
    QTcpSocket* s = feed_;
    feed_ = nullptr;
    s->disconnect(this);
    if (graceful && s->state() == QAbstractSocket::ConnectedState) {
        // what is still to be written goes first; the socket outlives this object for that
        s->setParent(nullptr);
        connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
        QTimer::singleShot(5000, s, &QObject::deleteLater);
        s->disconnectFromHost();
    } else {
        s->abort();
        s->deleteLater();
    }
}

void LinkHandle::onLinkFeed(const QByteArray& packets, quint64 link)
{
    if (link == 0 || link != feedLink_ || feedWatch_)
        return;
    if (feedAll_.size() + packets.size() <= kMaxFeedKept)
        feedAll_ += packets;
    if (feed_ && feed_->state() == QAbstractSocket::ConnectedState)
        feed_->write(packets);
}

void LinkHandle::onFeedReadable()
{
    if (!feed_)
        return;
    const QByteArray data = feed_->readAll();
    if (!feedWatch_ || !session_ || feedLink_ == 0)
        return;
    feedIn_ += data;
    const qsizetype whole = feed::WholePackets(feedIn_);
    if (whole <= 0)
        return;
    session_->watchFeed(feedLink_, feedIn_.left(whole));
    feedIn_.remove(0, whole);
}

void LinkHandle::setStatus(const QString& line)
{
    QTimer::singleShot(0, this, [this, line] {
        // a park while already at the hold point says "ready" again: MatchController waits for it to finish a match
        if (line == status_ && line != QLatin1String("ready"))
            return;
        status_ = line;
        emit statusChanged(line);
    });
}
