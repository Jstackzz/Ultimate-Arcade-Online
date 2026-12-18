#include "GameLink.h"

#include "../GamePipe.h"
#include "../GameSession.h"
#include "../InputHub.h"
#include "../Report.h"
#include "../Settings.h"
#include "../TestPad.h"
#include "LinkHandle.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QKeyEvent>
#include <QLocalSocket>
#include <QMap>
#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QScreen>
#include <QTimer>
#include <QWheelEvent>

#include <cstdio>

#include <windows.h>

void OnlineMirror::setState(const QJsonObject& s)
{
    if (s == s_)
        return;
    s_ = s;
    emit changed();
}

GameLink::GameLink(GameSession* session, Settings* settings, InputHub* input, qint64 launcherPid, QObject* parent)
    : QObject(parent), session_(session), settings_(settings), input_(input), launcherPid_(launcherPid)
{
    online_.setCall([this](const QString& name, const QJsonValue& arg) {
        QJsonObject m{{QStringLiteral("t"), QStringLiteral("call")}, {QStringLiteral("name"), name}};
        if (!arg.isUndefined() && !arg.isNull())
            m.insert(QStringLiteral("arg"), arg);
        send(m);
    });
    // what the game changes in the settings, the launcher writes
    if (settings_)
        settings_->setWriter([this](const QString& key, const QVariant& value) {
            send({{QStringLiteral("t"), QStringLiteral("set")}, {QStringLiteral("key"), key},
                  {QStringLiteral("value"), GamePipe::toJson(value)}});
        });
    if (session_) {
        connect(session_, &GameSession::linkStarted, this, [this](const QString& set) {
            send({{QStringLiteral("t"), QStringLiteral("linkStarted")}, {QStringLiteral("set"), set}});
        });
        connect(session_, &GameSession::linkParked, this,
                [this] { send({{QStringLiteral("t"), QStringLiteral("linkParked")}}); });
    }
}

GameLink::~GameLink()
{
    for (LinkHandle* h : handles_)
        delete h;
    handles_.clear();
    if (settings_)
        settings_->setWriter(nullptr);
}

bool GameLink::connectTo(const QString& serverName)
{
    auto* s = new QLocalSocket;
    pipe_ = new GamePipe(s, this);
    connect(pipe_, &GamePipe::received, this, &GameLink::onMessage);
    // the launcher went (closed, crashed, a test stopped it): this process goes too
    connect(pipe_, &GamePipe::closed, this, &GameLink::quitRequested, Qt::QueuedConnection);
    s->connectToServer(serverName);
    if (!s->waitForConnected(10000)) {
        fprintf(stderr, "game: the launcher's pipe %s could not be reached: %s\n", qPrintable(serverName),
                qPrintable(s->errorString()));
        return false;
    }
    send({{QStringLiteral("t"), QStringLiteral("hello")}, {QStringLiteral("pid"), QCoreApplication::applicationPid()}});
    return true;
}

void GameLink::send(const QJsonObject& message)
{
    if (pipe_)
        pipe_->send(message);
}

void GameLink::sendLine(const QString& line)
{
    fprintf(stdout, "%s\n", qPrintable(line));
    fflush(stdout);
}

void GameLink::windowState(bool open, const QString& set, const QString& mode, bool active)
{
    const QJsonObject m{{QStringLiteral("t"), QStringLiteral("window")}, {QStringLiteral("open"), open},
                        {QStringLiteral("set"), set}, {QStringLiteral("mode"), mode}, {QStringLiteral("active"), active}};
    if (m == lastWindow_)
        return;
    lastWindow_ = m;
    send(m);
}

void GameLink::allowLauncher()
{
    if (launcherPid_ > 0)
        AllowSetForegroundWindow(DWORD(launcherPid_));
}

void GameLink::placeNear(const QJsonValue& launcher)
{
    // a window that opens goes to the launcher's screen (full screen there; in a window, at its own place from last
    // time if that is on this screen); one that is open stays where the player has it
    if (!window_ || window_->isVisible() || !launcher.isArray() || launcher.toArray().size() != 4)
        return;
    const QJsonArray a = launcher.toArray();
    const QPoint centre(a.at(0).toInt() + a.at(2).toInt() / 2, a.at(1).toInt() + a.at(3).toInt() / 2);
    for (QScreen* s : QGuiApplication::screens())
        if (s->geometry().contains(centre)) {
            window_->setScreen(s);
            return;
        }
}

void GameLink::openHandle(int h, const QString& gameId, const QString& dir)
{
    if (handles_.contains(h))
        return;
    auto* l = new LinkHandle(session_, gameId, dir, this);
    handles_.insert(h, l);
    connect(l, &LinkHandle::statusChanged, this, [this, h](const QString& line) {
        send({{QStringLiteral("t"), QStringLiteral("status")}, {QStringLiteral("h"), h}, {QStringLiteral("line"), line}});
    });
    connect(l, &LinkHandle::gone, this, [this, h, l] {
        send({{QStringLiteral("t"), QStringLiteral("gone")}, {QStringLiteral("h"), h}});
        if (handles_.value(h) == l)
            handles_.remove(h);
        l->deleteLater();
    });
    l->start();
}

void GameLink::onMessage(const QJsonObject& m)
{
    const QString t = m.value(QStringLiteral("t")).toString();
    const auto str = [&m](const char* key) { return m.value(QLatin1String(key)).toString(); };
    if (t == QLatin1String("play")) {
        if (!session_ || !window_)
            return;
        // the window of a series between two matches is up already: the game takes its place there (Training for the
        // search that goes on), the window stays as it is
        const bool shown = window_->isVisible();
        placeNear(m.value(QStringLiteral("launcher")));
        session_->play(str("set"), str("mode"));
        QMetaObject::invokeMethod(window_, shown ? "switchTo" : "open", Q_ARG(QVariant, str("set")),
                                  Q_ARG(QVariant, str("mode")));
    } else if (t == QLatin1String("net")) {
        if (!session_ || !window_)
            return;
        const bool shown = window_->isVisible();
        placeNear(m.value(QStringLiteral("launcher")));
        session_->playNet(str("set"), m.value(QStringLiteral("side")).toInt(), m.value(QStringLiteral("port")).toInt(),
                          str("peer"), m.value(QStringLiteral("delay")).toInt());
        QMetaObject::invokeMethod(window_, shown ? "switchTo" : "open", Q_ARG(QVariant, str("set")),
                                  Q_ARG(QVariant, QStringLiteral("net")));
    } else if (t == QLatin1String("front")) {
        if (window_ && window_->isVisible())
            QMetaObject::invokeMethod(window_, "bringForward");
    } else if (t == QLatin1String("close")) {
        if (window_ && window_->isVisible())
            QMetaObject::invokeMethod(window_, "leaveGame");
        else if (session_)
            session_->stop();
    } else if (t == QLatin1String("stop")) {
        if (session_)
            session_->stop();
    } else if (t == QLatin1String("quit")) {
        emit quitRequested();
    } else if (t == QLatin1String("open")) {
        openHandle(m.value(QStringLiteral("h")).toInt(), str("game"), str("dir"));
    } else if (t == QLatin1String("cmd")) {
        if (LinkHandle* l = handles_.value(m.value(QStringLiteral("h")).toInt())) {
            placeNear(m.value(QStringLiteral("launcher")));  // a match's start: its window comes up there
            l->command(str("line"));
        }
    } else if (t == QLatin1String("drop")) {
        if (LinkHandle* l = handles_.take(m.value(QStringLiteral("h")).toInt())) {
            l->disconnect(this);
            l->quit();
            l->deleteLater();
        }
    } else if (t == QLatin1String("settings")) {
        if (settings_)
            settings_->reload();
        if (input_)
            input_->reloadControls();
    } else if (t == QLatin1String("online")) {
        online_.setState(m.value(QStringLiteral("s")).toObject());
    } else if (t == QLatin1String("notice")) {
        emit online_.notice(str("text"));
    } else if (t == QLatin1String("test")) {
        runStep(str("step"));
    } else if (t == QLatin1String("shot")) {
        shot(str("file"), m.value(QStringLiteral("frame")).toBool());
    } else if (t == QLatin1String("report")) {  // tests: as F3 (--online-test report_after=)
        report();
    }
}

void GameLink::report()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - lastReport_ < report::kGapMs)
        return;
    lastReport_ = now;
    const QString dir = report::newFolder(settings_->dataDir());
    QJsonArray files;
    auto save = [&](const QString& name, const QByteArray& data) {
        QFile f(dir + QLatin1Char('/') + name);
        if (!data.isEmpty() && f.open(QIODevice::WriteOnly) && f.write(data) == data.size())
            files.append(name);
    };
    // the window, once (grabbing it stalls its drawing for a moment; the game's thread runs on)
    if (window_ && window_->isVisible())
        save(QStringLiteral("final.jpg"), report::jpeg(window_->grabWindow()));
    QImage frame;
    quint64 serial = 0;
    if (session_ && session_->frames()->take(frame, serial) && frame.save(dir + QStringLiteral("/frame.png")))
        files.append(QStringLiteral("frame.png"));
    const QString set = session_ ? session_->set() : QString();
    const QString mode = session_ ? session_->mode() : QString();
    QStringList more{QStringLiteral("shown frame: %1").arg(serial)};
    if (session_ && session_->linkActive())
        more << QStringLiteral("match: %1, ping %2 ms, rollback %3 frames, %4")
                    .arg(session_->linkNames())
                    .arg(session_->netPing())
                    .arg(session_->netRollback())
                    .arg(session_->netStatus());
    save(QStringLiteral("info.txt"),
         report::info(QStringLiteral("the game's window"), set, mode, settings_, window_, more).toUtf8());
    sendLine(QStringLiteral("report: %1 files in %2").arg(files.size()).arg(QFileInfo(dir).fileName()));
    send({{QStringLiteral("t"), QStringLiteral("report")}, {QStringLiteral("dir"), dir}, {QStringLiteral("set"), set},
          {QStringLiteral("mode"), mode}, {QStringLiteral("files"), files}});
}

namespace {
QString Describe(QQuickWindow* w, const QString& what)
{
    static const char* const kinds[] = {"hidden", "automatic", "windowed", "minimized", "maximized", "full screen"};
    const QRect g = w->geometry(), f = w->frameGeometry();
    const QRect s = w->screen() ? w->screen()->geometry() : QRect();
    return QString::asprintf("%s: %s, %d,%d %dx%d (frame %d,%d %dx%d), screen %d,%d %dx%d%s", qPrintable(what),
                             w->isVisible() ? kinds[w->visibility()] : "closed", g.x(), g.y(), g.width(), g.height(),
                             f.x(), f.y(), f.width(), f.height(), s.x(), s.y(), s.width(), s.height(),
                             w->isActive() ? ", ACTIVE" : "");
}
}  // namespace

void GameLink::shot(const QString& file, bool frame)
{
    bool ok = false;
    if (window_ && window_->isVisible()) {
        ok = window_->grabWindow().save(file);
        sendLine(Describe(window_, QFileInfo(file).fileName()));
    }
    if (frame && session_) {
        QImage img;
        quint64 serial = 0;
        if (session_->frames()->take(img, serial))
            img.save(file + QStringLiteral(".frame.png"));
    }
    send({{QStringLiteral("t"), QStringLiteral("shot")}, {QStringLiteral("file"), file}, {QStringLiteral("ok"), ok}});
}

void GameLink::runStep(const QString& s)
{
    // the --shot harness's steps (main.cpp lists them), each sent at its time by the launcher, for this window
    static const QMap<QString, int> keys = {{"enter", Qt::Key_Return}, {"u", Qt::Key_U}, {"j", Qt::Key_J},
                                            {"i", Qt::Key_I}, {"left", Qt::Key_Left}, {"right", Qt::Key_Right},
                                            {"up", Qt::Key_Up}, {"down", Qt::Key_Down}, {"esc", Qt::Key_Escape}};
    QQuickWindow* w = window_;
    if (s.startsWith(QLatin1String("describe:"))) {
        if (w && w->isVisible())
            sendLine(Describe(w, s.mid(9)));
        else
            sendLine(s.mid(9) + QStringLiteral(": no window"));
    } else if (s.startsWith(QLatin1String("nav:"))) {
        if (input_)
            emit input_->nav(s.mid(4));
    } else if (s == QLatin1String("front")) {
        if (w && w->isVisible()) {
            QMetaObject::invokeMethod(w, "bringForward");
            TestPad::bringToFront(w);  // in front for real, as the player's Alt+Tab puts it
        }
    } else if (s == QLatin1String("close")) {
        if (w && w->isVisible())
            w->close();  // as its X (or Alt+F4) does: GameMain's onClosing decides
    } else if (s == QLatin1String("f11")) {
        if (w)
            QMetaObject::invokeMethod(w, "toggleFullScreen");
    } else if (s == QLatin1String("altenter") || s == QLatin1String("f3")) {
        if (w) {
            const int key = s == QLatin1String("f3") ? Qt::Key_F3 : Qt::Key_Return;
            const Qt::KeyboardModifiers mods = s == QLatin1String("f3") ? Qt::NoModifier : Qt::AltModifier;
            QKeyEvent down(QEvent::KeyPress, key, mods);
            QKeyEvent up(QEvent::KeyRelease, key, mods);
            QCoreApplication::sendEvent(w, &down);
            QCoreApplication::sendEvent(w, &up);
        }
    } else if (s.startsWith(QLatin1String("hold:"))) {
        const QStringList p = s.mid(5).split(':');
        const int key = keys.value(p.value(0), 0);
        const int ms = p.value(1).toInt();
        InputHub* in = input_;
        if (!in)
            return;
        in->keyEvent(key, true, false);
        for (int r = 500; r < ms; r += 33)
            QTimer::singleShot(r, Qt::PreciseTimer, in, [in, key] { in->keyEvent(key, true, true); });
        QTimer::singleShot(ms, Qt::PreciseTimer, in, [in, key] { in->keyEvent(key, false, false); });
    } else if (s.startsWith(QLatin1String("key:"))) {
        const int key = keys.value(s.mid(4), 0);
        InputHub* in = input_;
        if (!in)
            return;
        in->keyEvent(key, true, false);
        QTimer::singleShot(100, Qt::PreciseTimer, in, [in, key] { in->keyEvent(key, false, false); });
    } else if (s.startsWith(QLatin1String("vpad:"))) {
        if (pad_)
            pad_->press(s.mid(5));
    } else {
        // the mouse: move|click|rclick|mdown|mup|wheel : x , y [, n], in the window's own pixels
        static const QRegularExpression mouseStep(
            QStringLiteral("^(move|click|rclick|mdown|mup|wheel):(-?\\d+),(-?\\d+)(?:,(-?\\d+))?$"));
        const QRegularExpressionMatch mm = mouseStep.match(s);
        if (!mm.hasMatch() || !w)
            return;
        const QString what = mm.captured(1);
        const QPointF at(mm.captured(2).toInt(), mm.captured(3).toInt());
        const int n = mm.captured(4).isEmpty() ? 1 : mm.captured(4).toInt();
        QPointer<QQuickWindow> target = w;
        auto mouse = [target, at](QEvent::Type type, Qt::MouseButton button, Qt::MouseButtons down) {
            if (target) {
                QMouseEvent e(type, at, target->mapToGlobal(at), button, down, Qt::NoModifier);
                QCoreApplication::sendEvent(target, &e);
            }
        };
        mouse(QEvent::MouseMove, Qt::NoButton, Qt::NoButton);
        if (what == QLatin1String("click") || what == QLatin1String("rclick")) {
            const Qt::MouseButton b = what == QLatin1String("click") ? Qt::LeftButton : Qt::RightButton;
            QTimer::singleShot(150, this, [mouse, b] { mouse(QEvent::MouseButtonPress, b, b); });
            QTimer::singleShot(250, this, [mouse, b] { mouse(QEvent::MouseButtonRelease, b, Qt::NoButton); });
        } else if (what == QLatin1String("mdown")) {
            QTimer::singleShot(150, this, [mouse] { mouse(QEvent::MouseButtonPress, Qt::LeftButton, Qt::LeftButton); });
        } else if (what == QLatin1String("mup")) {
            QTimer::singleShot(150, this, [mouse] { mouse(QEvent::MouseButtonRelease, Qt::LeftButton, Qt::NoButton); });
        } else if (what == QLatin1String("wheel")) {
            QTimer::singleShot(150, this, [target, at, n] {
                if (target) {
                    QWheelEvent e(at, target->mapToGlobal(at), QPoint(), QPoint(0, 120 * n), Qt::NoButton,
                                  Qt::NoModifier, Qt::NoScrollPhase, false);
                    QCoreApplication::sendEvent(target, &e);
                }
            });
        }
    }
}
