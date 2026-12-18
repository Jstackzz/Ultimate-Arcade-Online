#include "GameHost.h"

#include "GamePipe.h"
#include "Settings.h"
#include "online/AppPaths.h"
#include "online/GameProcess.h"
#include "online/OnlineHub.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQuickWindow>
#include <QRandomGenerator>

#include <cstdio>

#include <windows.h>

namespace {
GameHost* g_host = nullptr;

// what the game's screens may ask of the online hub (OnlineHub.h): its search's and match's buttons there
const char* const kOnlineCalls[] = {"accept",       "decline",    "declineAndSearchOn", "cancelSearch",
                                    "standDown",    "stopWatching", "leaveLobby",       "rate",
                                    "rematch",      "leaveSeries",  "clearResult",       "answerInvite"};
}  // namespace

GameHost::GameHost(Settings* settings, QObject* parent) : QObject(parent), settings_(settings)
{
    g_host = this;
    onlineTimer_.setSingleShot(true);
    onlineTimer_.setInterval(0);
    connect(&onlineTimer_, &QTimer::timeout, this, &GameHost::sendOnline);
    idleTimer_.setSingleShot(true);
    idleTimer_.setInterval(1500);
    connect(&idleTimer_, &QTimer::timeout, this, [this] {
        if (open_ || !handles_.isEmpty() || !running())
            return;
        applog::write(QStringLiteral("game: nothing wants the game's process: it ends"));
        quitting_ = true;
        send({{QStringLiteral("t"), QStringLiteral("quit")}});
    });
    // the launcher's settings changed (its Settings screen): the game reads the file again. Not the ones the game
    // itself sent (writeFromGame)
    if (settings_)
        connect(settings_, &Settings::changed, this, [this] {
            if (!fromGame_ && running())
                send({{QStringLiteral("t"), QStringLiteral("settings")}});
        });
}

GameHost::~GameHost()
{
    shutdown(2000);
    if (job_)
        CloseHandle(job_);
    if (g_host == this)
        g_host = nullptr;
}

GameHost* GameHost::instance() { return g_host; }

QString GameHost::program() const
{
    return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("UltimateArcadeGame.exe"));
}

qint64 GameHost::pid() const { return running() ? proc_->processId() : 0; }

void GameHost::setOnline(OnlineHub* hub)
{
    online_ = hub;
    if (!hub)
        return;
    auto later = [this] { onlineTimer_.start(); };
    connect(hub, &OnlineHub::matchChanged, this, later);
    connect(hub, &OnlineHub::lobbyChanged, this, later);
    connect(hub, &OnlineHub::inviteChanged, this, later);
    connect(hub, &OnlineHub::tick, this, later);
    connect(hub, &OnlineHub::notice, this, [this](const QString& text) {
        if (running())
            send({{QStringLiteral("t"), QStringLiteral("notice")}, {QStringLiteral("text"), text}});
    });
}

void GameHost::sendOnline()
{
    if (!online_ || !running())
        return;
    auto p = [this](const char* name) { return online_->property(name); };
    const QVariantMap lobby = p("lobby").toMap();
    QJsonObject s{
        {QStringLiteral("phase"), p("phase").toString()},
        {QStringLiteral("phaseText"), p("phaseText").toString()},
        {QStringLiteral("searchGame"), p("searchGame").toString()},
        {QStringLiteral("searchRanked"), p("searchRanked").toBool()},
        {QStringLiteral("searchSeconds"), p("searchSeconds").toInt()},
        {QStringLiteral("found"), QJsonObject::fromVariantMap(p("found").toMap())},
        {QStringLiteral("acceptSeconds"), p("acceptSeconds").toInt()},
        {QStringLiteral("autoAccepted"), p("autoAccepted").toBool()},
        {QStringLiteral("matchStage"), p("matchStage").toString()},
        {QStringLiteral("account"), p("account").toString()},
        {QStringLiteral("invitation"), QJsonObject::fromVariantMap(p("invitation").toMap())},
        {QStringLiteral("inviteSeconds"), p("inviteSeconds").toInt()},
        {QStringLiteral("series"), QJsonObject::fromVariantMap(p("series").toMap())},
        {QStringLiteral("seriesSeconds"), p("seriesSeconds").toInt()},
        {QStringLiteral("result"), QJsonObject::fromVariantMap(p("result").toMap())},
        {QStringLiteral("willSearchOn"), p("willSearchOn").toBool()},
        {QStringLiteral("lobby"), QJsonObject{{QStringLiteral("id"), lobby.value(QStringLiteral("id")).toString()},
                                              {QStringLiteral("rating"), QJsonObject::fromVariantMap(
                                                                             lobby.value(QStringLiteral("rating")).toMap())}}},
        {QStringLiteral("canRate"), p("canRate").toBool()},
        {QStringLiteral("rateSeconds"), p("rateSeconds").toInt()},
    };
    if (s == lastOnline_)
        return;
    lastOnline_ = s;
    send({{QStringLiteral("t"), QStringLiteral("online")}, {QStringLiteral("s"), s}});
}

bool GameHost::ensureProcess(QString* error)
{
    if (running() && quitting_) {
        // it was ending (nothing wanted it a moment ago): that one goes first
        proc_->waitForFinished(3000);
        if (running())
            proc_->kill();
        proc_->waitForFinished(1000);
    }
    if (running())
        return true;
    if (!QFileInfo(program()).isFile()) {
        if (error)
            *error = tr("UltimateArcadeGame.exe is missing beside UltimateArcade.exe.");
        return false;
    }
    if (!server_) {
        server_ = new QLocalServer(this);
        server_->setSocketOptions(QLocalServer::UserAccessOption);
        serverName_ = QStringLiteral("UltimateArcade-%1-%2")
                          .arg(QCoreApplication::applicationPid())
                          .arg(QRandomGenerator::global()->generate(), 8, 16, QLatin1Char('0'));
        if (!server_->listen(serverName_)) {
            if (error)
                *error = tr("The game could not be reached (%1).").arg(server_->errorString());
            delete server_;
            server_ = nullptr;
            return false;
        }
        connect(server_, &QLocalServer::newConnection, this, [this] {
            while (QLocalSocket* s = server_->nextPendingConnection()) {
                if (pipe_)
                    pipe_->deleteLater();
                pipe_ = new GamePipe(s, this);
                connect(pipe_, &GamePipe::received, this, &GameHost::onMessage);
            }
        });
    }
    if (pipe_) {
        pipe_->deleteLater();
        pipe_ = nullptr;
    }
    waiting_.clear();
    lastOnline_ = QJsonObject();
    quitting_ = false;
    auto* p = new QProcess(this);
    p->setProgram(program());
    p->setArguments(QStringList{QStringLiteral("--host"), serverName_, QStringLiteral("--launcher-pid"),
                                QString::number(QCoreApplication::applicationPid())} +
                    gameArgs_);
    p->setProcessChannelMode(QProcess::ForwardedChannels);  // tests read the game's lines with the launcher's
    connect(p, &QProcess::finished, this, &GameHost::onFinished);
    p->start();
    if (!p->waitForStarted(10000)) {
        if (error)
            *error = tr("The game did not start (%1).").arg(p->errorString());
        delete p;
        return false;
    }
    proc_ = p;
    // the game's process ends with this one, whatever ends it (a crash, a test stopping it): a job object
    if (!job_) {
        job_ = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &info, sizeof(info));
    }
    if (HANDLE h = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, DWORD(p->processId()))) {
        AssignProcessToJobObject(job_, h);
        CloseHandle(h);
    }
    applog::write(QStringLiteral("game: started %1 (process %2)").arg(program()).arg(p->processId()));
    return true;
}

void GameHost::send(const QJsonObject& message)
{
    if (pipe_ && pipe_->isOpen() && waiting_.isEmpty()) {
        pipe_->send(message);
        return;
    }
    waiting_ << message;
}

void GameHost::allowForeground()
{
    // the game's window comes forward when this one, in front, asks it to (Windows lets only the foreground process
    // give the foreground away)
    if (const qint64 id = pid())
        AllowSetForegroundWindow(DWORD(id));
}

// the launcher's window, [x, y, w, h]: the game's window opens on its screen (full screen there, as the setting has it)
static QJsonArray LauncherRect()
{
    for (QWindow* w : QGuiApplication::topLevelWindows())
        if (w->isVisible() && qobject_cast<QQuickWindow*>(w)) {
            const QRect g = w->geometry();
            return {g.x(), g.y(), g.width(), g.height()};
        }
    return {};
}

void GameHost::play(const QString& set, const QString& mode)
{
    QString err;
    if (!ensureProcess(&err)) {
        emit crashed(err);
        return;
    }
    idleTimer_.stop();
    setWindow(true, set, mode, false);
    allowForeground();
    send({{QStringLiteral("t"), QStringLiteral("play")}, {QStringLiteral("set"), set}, {QStringLiteral("mode"), mode},
          {QStringLiteral("launcher"), LauncherRect()}});
}

void GameHost::playNet(const QString& set, int side, int port, const QString& peer, int delay)
{
    QString err;
    if (!ensureProcess(&err)) {
        emit crashed(err);
        return;
    }
    idleTimer_.stop();
    setWindow(true, set, QStringLiteral("net"), false);
    allowForeground();
    send({{QStringLiteral("t"), QStringLiteral("net")}, {QStringLiteral("set"), set}, {QStringLiteral("side"), side},
          {QStringLiteral("port"), port}, {QStringLiteral("peer"), peer}, {QStringLiteral("delay"), delay},
          {QStringLiteral("launcher"), LauncherRect()}});
}

void GameHost::bringForward()
{
    if (!running())
        return;
    allowForeground();
    send({{QStringLiteral("t"), QStringLiteral("front")}});
}

void GameHost::close()
{
    if (running())
        send({{QStringLiteral("t"), QStringLiteral("close")}});
}

void GameHost::stopGame()
{
    if (running())
        send({{QStringLiteral("t"), QStringLiteral("stop")}});
}

void GameHost::shutdown(int waitMs)
{
    idleTimer_.stop();
    if (!running())
        return;
    quitting_ = true;
    send({{QStringLiteral("t"), QStringLiteral("quit")}});
    if (pipe_ && pipe_->socket())
        pipe_->socket()->waitForBytesWritten(500);
    if (!proc_->waitForFinished(waitMs)) {
        proc_->kill();
        proc_->waitForFinished(1000);
    }
}

int GameHost::openHandle(GameProcess* p, const QString& gameId, const QString& sessionDir, QString* error)
{
    if (!ensureProcess(error))
        return 0;
    idleTimer_.stop();
    const int h = nextHandle_++;
    handles_.insert(h, p);
    send({{QStringLiteral("t"), QStringLiteral("open")}, {QStringLiteral("h"), h}, {QStringLiteral("game"), gameId},
          {QStringLiteral("dir"), sessionDir}});
    return h;
}

void GameHost::command(int handle, const QString& line)
{
    if (!handles_.contains(handle))
        return;
    QJsonObject m{{QStringLiteral("t"), QStringLiteral("cmd")}, {QStringLiteral("h"), handle}, {QStringLiteral("line"), line}};
    if (line.startsWith(QLatin1String("start "))) {
        allowForeground();  // the match's window comes up, in front if the launcher was
        m.insert(QStringLiteral("launcher"), LauncherRect());
    }
    send(m);
}

void GameHost::dropHandle(int handle)
{
    if (!handles_.remove(handle))
        return;
    if (running())
        send({{QStringLiteral("t"), QStringLiteral("drop")}, {QStringLiteral("h"), handle}});
    quitWhenIdle();
}

void GameHost::quitWhenIdle()
{
    if (!open_ && handles_.isEmpty() && running())
        idleTimer_.start();
}

void GameHost::setWindow(bool open, const QString& set, const QString& mode, bool active)
{
    const bool wasOpen = open_;
    if (open_ == open && set_ == set && mode_ == mode && active_ == active)
        return;
    open_ = open;
    set_ = set;
    mode_ = mode;
    active_ = open && active;
    emit windowChanged();
    if (wasOpen && !open) {
        emit closed();
        quitWhenIdle();
    }
}

void GameHost::onMessage(const QJsonObject& m)
{
    const QString t = m.value(QStringLiteral("t")).toString();
    if (t == QLatin1String("hello")) {
        const QList<QJsonObject> queued = waiting_;
        waiting_.clear();
        for (const QJsonObject& q : queued)
            pipe_->send(q);
        onlineTimer_.start();
    } else if (t == QLatin1String("window")) {
        setWindow(m.value(QStringLiteral("open")).toBool(), m.value(QStringLiteral("set")).toString(),
                  m.value(QStringLiteral("mode")).toString(), m.value(QStringLiteral("active")).toBool());
    } else if (t == QLatin1String("status")) {
        if (GameProcess* p = handles_.value(m.value(QStringLiteral("h")).toInt()))
            p->onStatus(m.value(QStringLiteral("line")).toString());
    } else if (t == QLatin1String("gone")) {
        const int h = m.value(QStringLiteral("h")).toInt();
        if (GameProcess* p = handles_.take(h))
            p->onGone();
        quitWhenIdle();
    } else if (t == QLatin1String("linkStarted")) {
        emit linkStarted(m.value(QStringLiteral("set")).toString());
    } else if (t == QLatin1String("linkParked")) {
        emit linkParked();
    } else if (t == QLatin1String("set")) {
        if (settings_) {
            fromGame_ = true;
            settings_->writeFromGame(m.value(QStringLiteral("key")).toString(),
                                     GamePipe::fromJson(m.value(QStringLiteral("value"))));
            fromGame_ = false;
        }
    } else if (t == QLatin1String("call")) {
        const QString name = m.value(QStringLiteral("name")).toString();
        bool known = false;
        for (const char* c : kOnlineCalls)
            known = known || name == QLatin1String(c);
        if (online_ && known) {
            const QByteArray method = name.toLatin1();
            if (name == QLatin1String("leaveSeries") || name == QLatin1String("answerInvite"))
                // a bool: the search it came from goes on (LEAVE) or not (BACK); an invite accepted or declined
                QMetaObject::invokeMethod(online_, method.constData(),
                                          Q_ARG(bool, m.value(QStringLiteral("arg")).toBool(name == QLatin1String("leaveSeries"))));
            else if (m.contains(QStringLiteral("arg")))
                QMetaObject::invokeMethod(online_, method.constData(), Q_ARG(int, m.value(QStringLiteral("arg")).toInt()));
            else
                QMetaObject::invokeMethod(online_, method.constData());
        }
    }
    emit message(m);
}

void GameHost::onFinished(int exitCode, QProcess::ExitStatus status)
{
    auto* p = qobject_cast<QProcess*>(sender());
    if (p && p != proc_) {  // one that was already let go
        p->deleteLater();
        return;
    }
    const bool unexpected = !quitting_ || status == QProcess::CrashExit;
    applog::write(QStringLiteral("game: its process ended (code 0x%1%2)")
                      .arg(quint32(exitCode), 0, 16)
                      .arg(unexpected ? QStringLiteral(", unexpectedly") : QString()));
    if (proc_) {
        proc_->deleteLater();
        proc_ = nullptr;
    }
    if (pipe_) {
        pipe_->deleteLater();
        pipe_ = nullptr;
    }
    waiting_.clear();
    quitting_ = false;
    const auto handles = handles_;
    handles_.clear();
    for (const QPointer<GameProcess>& h : handles)
        if (h)
            h->onProcessEnded(exitCode, unexpected);
    setWindow(false, set_, mode_, false);
    if (unexpected)
        emit crashed(tr("The game closed unexpectedly (code 0x%1). The launcher is still here: choose it again.")
                         .arg(quint32(exitCode), 0, 16));
}
