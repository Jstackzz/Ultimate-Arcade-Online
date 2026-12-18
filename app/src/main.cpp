// Ultimate Arcade Online (MK Arcade Online up to 0.1.2): the arcade Mortal Kombat games (MK1, MK2, MK3, UMK3) from the
// player's own ROM sets, in one controller-driven app: the menus, the games and rollback netplay in the same window.
//
//   UltimateArcade.exe                 the app
//   UltimateArcade.exe --net-test set=umk3 side=1 port=7101 peer=127.0.0.1:7102 delay=2 frames=3000 log=a.txt
//                [join=1] [seed=swap|<number>] [shots=<folder>]
//                                      two of these (sides 1 and 2) play scripted inputs against each other and
//                                      write their states' hashes every 300 frames: the two logs must match.
//                                      join=1 runs a match's power-on and join first; seed= sets the versus stage
//                                      from that seed ("swap": the two swap one, as Direct Connect does)
//   UltimateArcade.exe --training-test set=mk2 frames=6000 log=x.txt [shots=<folder>] [roms=<folder>]
//                                      without a window: Training mode played by a script (attacks against each
//                                      dummy for frames frames in all, a recording, the other side, the run meter,
//                                      back to fighter select, a match won with the refills off), health, clock and
//                                      run meter into log every 300 frames; its last line is RESULT ok or FAILED
//   UltimateArcade.exe --online-test name=a pass=secret game=umk3 ranked=0 matches=1 autoplay=attack
//                [server=127.0.0.1:7777 fp=<sha256 hex>] [port=7201] [roms=<folder>] [timeout=300]
//                [lobby=host|join [mode=kombat|sparring] [codefile=<file>]] [leave_after=<seconds>]
//                [players=<game> [say=<text>] [expect=<text>]]   PLAYERS ONLINE: opens that game's room, says the text
//                                      once another player is listed, passes once the expected text came from another
//                [lobby=host invite=<name>] [invited=accept|decline|ignore] [noplay=1]   lobby invites: the host
//                                      invites that player and expects the answer given; an `invited=` copy with no
//                                      lobby waits to be invited and answers so; noplay=1 ends it at the answer
//                [lobby=watch [codefile=<file>] [watch_after=<seconds>]] [watch=<n>] [hashlog=<file>]
//                                      spectating: joins the lobby (the code file's, else the game's first listed)
//                                      to watch, once its match has run watch_after seconds (a late viewer), and
//                                      passes once n matches were watched to their end with the players' result and
//                                      no checkpoint out of step. hashlog: every copy appends the state's hash at
//                                      each checkpoint of each match it plays or watches ("match <id> p1|p2|watch
//                                      frame <n> state <hash>"), for tools/py/spectate_test.py
//                [lobby=host koth=1] [rate=<0-10>]   King of the Hill: the host makes one; joiners of a full one
//                                      wait in line and watch (watch=<n>), the winner stays; rate: each win this
//                                      copy watched gets that respect
//                [tour=host|join|quick [size=8|16] [double=1] [start=<players>] [codefile=<file>] [expect_place=<n>]]
//                                      tournaments: makes one (size= places, start= players that start it early), joins
//                                      the one in codefile= (the host writes it) or the nearest to full, says ready for
//                                      each of its matches and passes once it is over; expect_place= fails the test
//                                      when this player did not end there; tourwatch=1: with no match of its own it
//                                      watches the matches being played (READY on its own ends a watch); a watch out
//                                      of step with the players fails it, and its end says how many ended as theirs
//                                      without a window: signs in (creating the account), searches, accepts and
//                                      plays the match with a script ("attack" walks in and punches, "idle" stands);
//                                      two of these, each with its own MKA_DATA_DIR, play a whole online match (or a
//                                      lobby's: one hosts, the other joins). tools/py/local_server.py runs a server
//   UltimateArcade.exe --input-test [steps]
//                                      InputHub under a script, with virtual controllers and no window: what every
//                                      button, trigger and key gives the games and the menus is printed, and the
//                                      remapping is exercised (InputTest.cpp lists the steps)
#include "GameSession.h"
#include "GameView.h"
#include "InputHub.h"
#include "InputTest.h"
#include "Library.h"
#include "Settings.h"
#include "Updater.h"
#include "Training.h"
#include "online/AppPaths.h"
#include "online/GameProcess.h"
#include "online/OnlineHub.h"
#include "online/Upnp.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QMap>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QWindow>
#include <QScreen>
#include <QTimer>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

#include <algorithm>
#include <cstdio>
#include <functional>
#include <memory>
#include <vector>

static int NetTest(QGuiApplication& app, const QStringList& args)
{
    QMap<QString, QString> kv;
    for (const QString& a : args)
        if (a.contains('='))
            kv[a.section('=', 0, 0)] = a.section('=', 1);
    Settings settings;
    if (kv.contains("roms"))
        settings.overrideRomDir(kv.value("roms"));
    GameSession session(nullptr);
    QObject::connect(&session, &GameSession::ended, &app, [&](const QString& why) {
        fprintf(stdout, "%s\n", qPrintable(why));
        fflush(stdout);
        app.exit(why == QLatin1String("test finished") ? 0 : 1);
    });
    session.playNetTest(kv.value("set", "umk3"), kv.value("side", "1").toInt(), kv.value("port", "7101").toInt(),
                        kv.value("peer", "127.0.0.1:7102"), kv.value("delay", "2").toInt(),
                        kv.value("frames", "3000").toInt(), kv.value("log"), kv.value("join") == QLatin1String("1"),
                        kv.value("seed"), kv.value("shots"));
    const int rc = app.exec();
    session.stop();
    return rc;
}

static int TrainingTest(QGuiApplication& app, const QStringList& args)
{
    QMap<QString, QString> kv;
    for (const QString& a : args)
        if (a.contains('='))
            kv[a.section('=', 0, 0)] = a.section('=', 1);
    Settings settings;
    if (kv.contains("roms"))
        settings.overrideRomDir(kv.value("roms"));
    Training training(&settings);
    Training::Test test;
    test.on = true;
    test.frames = kv.value("frames", "6000").toInt();
    test.log = kv.value("log");
    test.shots = kv.value("shots");
    training.setTest(test);
    GameSession session(nullptr);
    QObject::connect(&session, &GameSession::ended, &app, [&](const QString& why) {
        fprintf(stdout, "%s\n", qPrintable(why));
        fflush(stdout);
        app.exit(why == QLatin1String("test finished") ? 0 : 1);
    });
    session.play(kv.value("set", "umk3"), QStringLiteral("training"));
    const int rc = app.exec();
    session.stop();
    return rc;
}

static int OnlineTest(QGuiApplication& app, const QStringList& args)
{
    QMap<QString, QString> kv;
    for (const QString& a : args)
        if (a.contains('='))
            kv[a.section('=', 0, 0)] = a.section('=', 1);
    Settings settings;
    if (kv.contains("roms"))
        settings.overrideRomDir(kv.value("roms"));
    if (kv.contains("server"))
        settings.overrideServer(kv.value("server"), kv.value("fp"));
    if (kv.contains("port"))
        settings.overrideNetPort(kv.value("port").toInt());
    settings.setVolume(0);
    auto out = [](const QString& line) {
        fprintf(stdout, "%s\n", qPrintable(line));
        fflush(stdout);
    };
    GameSession session(nullptr);
    session.setAutoplay(kv.value("autoplay", "idle"));
    session.setHashLog(kv.value("hashlog"));
    GameProcess::setSession(&session);
    int rc = 2;
    {
        OnlineHub hub;
        // leave_after=N: N seconds into a match its player leaves it (the pause menu's LEAVE MATCH), as Online
        // Practice ends
        const int leaveAfter = kv.value("leave_after", "0").toInt();
        QObject::connect(&session, &GameSession::linkStatus, &hub, [&](const QString& line, quint64) {
            out(QStringLiteral("game: ") + line);
            if (leaveAfter > 0 && line.startsWith(QLatin1String("in_match")))
                QTimer::singleShot(leaveAfter * 1000, &hub, [&] {
                    out(QStringLiteral("test: leaving the match"));
                    hub.standDown();
                    session.stop();
                });
        });
        QObject::connect(&hub, &OnlineHub::notice, &app, [&](const QString& t) { out(QStringLiteral("notice: ") + t); });
        QObject::connect(&hub, &OnlineHub::matchChanged, &app, [&] {
            static QString last;
            const QString now = hub.phase() + QStringLiteral(": ") + hub.phaseText();
            if (now != last)
                out(QStringLiteral("phase ") + now);
            last = now;
        });
        QObject::connect(&hub, &OnlineHub::testFinished, &app, [&](bool ok, const QString& why) {
            out((ok ? QStringLiteral("TEST OK: ") : QStringLiteral("TEST FAILED: ")) + why);
            // the game parks and the server hears the series is left before the app goes
            QTimer::singleShot(3000, &app, [&app, ok] { app.exit(ok ? 0 : 1); });
        });
        QTimer::singleShot(kv.value("timeout", "300").toInt() * 1000, &app, [&] {
            out(QStringLiteral("TEST FAILED: timed out in phase ") + hub.phase());
            app.exit(2);
        });
        hub.setTestExtras(kv.value("players"), kv.value("say"), kv.value("expect"), kv.value("invite"),
                          kv.value("invited"), kv.value("noplay") == "1");
        hub.setTestWatch(kv.value("watch", "0").toInt(), kv.value("watch_after", "0").toInt(), kv.value("koth") == "1",
                         kv.value("rate", "-1").toInt());
        hub.setTournamentTest(kv.value("tour"), kv.value("size", "8").toInt(), kv.value("double") == "1",
                              kv.value("start", "0").toInt(), kv.value("expect_place", "0").toInt(),
                              kv.value("codefile"), kv.value("tourwatch") == "1");
        hub.setTestAccept(kv.value("accept", "1") != "0");
        hub.runTest(kv.value("name"), kv.value("pass"), kv.value("game", "umk3"), kv.value("ranked") == "1",
                    kv.value("matches", "1").toInt(), kv.value("lobby"), kv.value("mode", "kombat"),
                    kv.value("codefile"));
        rc = app.exec();
    }
    session.stop();
    return rc;
}

int main(int argc, char* argv[])
{
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Ultimate Arcade Online"));
    app.setOrganizationName(QString());

    const QStringList args = app.arguments();
    if (args.contains(QStringLiteral("--net-test")))
        return NetTest(app, args);
    if (args.contains(QStringLiteral("--training-test")))
        return TrainingTest(app, args);
    if (args.contains(QStringLiteral("--online-test")))
        return OnlineTest(app, args);
    if (args.contains(QStringLiteral("--input-test")))
        return InputTest(app, args);
    if (args.contains(QStringLiteral("--update-selftest")))
        return Updater::selfTest();

    QFont font(QStringLiteral("Bahnschrift"));
    font.setPixelSize(18);
    app.setFont(font);

    Settings settings;

    // One copy at a time per data folder (so tests with their own MKA_DATA_DIR run side by side). A second copy brings
    // the first one forward and leaves; it does not start a game or sign in, so it never takes the first one's account
    // from it. --shot (a picture of a screen, next to the player's own copy) and the test modes above skip this.
    QLockFile instanceLock(settings.dataDir() + QStringLiteral("/app.lock"));
    QLocalServer instanceServer;
    const QString instanceName = QStringLiteral("UltimateArcadeOnline-") +
        QString::fromLatin1(QCryptographicHash::hash(QDir::cleanPath(settings.dataDir()).toLower().toUtf8(),
                                                     QCryptographicHash::Sha1).toHex().left(20));
    if (!args.contains(QStringLiteral("--shot"))) {
        QDir().mkpath(settings.dataDir());
        instanceLock.setStaleLockTime(0);  // (a lock whose owner is gone is stale anyway)
        // a copy that has just updated itself waits for the old one to close
        const bool updated = args.contains(QStringLiteral("--updated")) || args.contains(QStringLiteral("--update-failed"));
        if (!instanceLock.tryLock(updated ? 30000 : 200)) {
            qint64 pid = 0;
            QString host, name;
#ifdef Q_OS_WIN
            if (instanceLock.getLockInfo(&pid, &host, &name) && pid > 0)
                AllowSetForegroundWindow(static_cast<DWORD>(pid));  // this one was started by the player: the first may come up
#endif
            QLocalSocket first;
            first.connectToServer(instanceName);
            if (first.waitForConnected(1500)) {
                first.write("front\n");
                first.waitForBytesWritten(1500);
                first.disconnectFromServer();
            }
            fprintf(stdout, "Ultimate Arcade Online is open already: brought forward\n");
            return 0;
        }
        QLocalServer::removeServer(instanceName);
        if (!instanceServer.listen(instanceName))
            applog::write(QStringLiteral("a second copy cannot be told to bring this one forward: %1").arg(instanceServer.errorString()));
    }

    InputHub input;
    Training training(&settings);
    GameSession session(&input);
    Library library(&settings);
    GameProcess::setSession(&session);
    // tests: MKA_AUTOPLAY=attack|idle plays the online matches by itself, as --online-test's autoplay= does, so a
    // --shot run can take a whole match and look at the screens after it
    if (qEnvironmentVariableIsSet("MKA_AUTOPLAY"))
        session.setAutoplay(qEnvironmentVariable("MKA_AUTOPLAY"));
    OnlineHub online;  // after the session: its matches' games close before it does
    Updater updater;   // asks GitHub for a newer release once, quietly; the menus offer it (UpdatePrompt.qml)

    qmlRegisterType<GameView>("MKArcade.Native", 1, 0, "GameView");
    qmlRegisterUncreatableType<GameSession>("MKArcade.Native", 1, 0, "GameSession", "use the session object");

    // development: --shot out.png [--nav accept,right,down] [--wait 4000] [--size 1920x1080] [--real-window]: press
    // those buttons one by one, save the launcher's window as a picture and quit (looking at a screen without a
    // person). The launcher and the game's window stay windows of --size (1600x900), and the player's window places
    // are left as they are; with --real-window the windows are as a player has them instead (the display settings,
    // so games full screen; their places from last time, kept for the next; --size only when given), to check the
    // display. Each picture prints the window's state: windowed, maximized or full screen, its place and size, its
    // screen's, and whether it is the active window. While a game is open its window is saved too, as <picture>-game.png
    const int shotAt = args.indexOf(QStringLiteral("--shot"));
    const bool realWindow = args.contains(QStringLiteral("--real-window"));
    auto arg = [&](const char* name, const QString& fallback) {
        const int i = args.indexOf(QLatin1String(name));
        return i >= 0 && i + 1 < args.size() ? args.at(i + 1) : fallback;
    };
    if (shotAt >= 0 && !realWindow) {
        settings.overrideFullscreen(false);
        const QStringList size = arg("--size", QStringLiteral("1600x900")).split('x');
        if (size.size() == 2)
            settings.overrideGameSize(QSize(size[0].toInt(), size[1].toInt()));
    }

    // UPnP opens the game port on the router (Settings, ONLINE). Never in a test: not with --shot, nor with MKA_NO_UPNP
    // set (what every test of the normal app sets), or a test would open a port on a real router. The one thing a test
    // may do is use a stand-in router on this PC (dev/upnp_location, a 127.0.0.1 address), which is never looked for
    // but given, so no real router is reached.
    UpnpMapper upnp;
    {
        const QUrl standIn(settings.value(QStringLiteral("dev/upnp_location"), QString()).toString());
        const bool standInHere = standIn.isValid() && (standIn.host() == QLatin1String("127.0.0.1") ||
                                                      standIn.host() == QLatin1String("localhost"));
        if (standInHere) upnp.setLocation(standIn);
        if ((shotAt >= 0 || qEnvironmentVariableIsSet("MKA_NO_UPNP")) && !standInHere)
            settings.overrideUpnpOff(true);
        auto mapped = std::make_shared<int>(0);  // the game port the router was asked for
        auto remap = [&settings, &upnp, mapped] {
            const int port = settings.upnp() && !settings.upnpForcedOff() && !settings.loopbackOnly() ? settings.netPort() : 0;
            if (port == *mapped) return;
            if (*mapped) upnp.stop();
            *mapped = port;
            if (port) upnp.map(static_cast<quint16>(port));
        };
        QObject::connect(&settings, &Settings::changed, &upnp, remap);
        remap();
    }

    QQmlApplicationEngine engine;
    // a second copy was started: this one comes forward (the game's window while a game is open, else the menus')
    QObject::connect(&instanceServer, &QLocalServer::newConnection, &app, [&instanceServer, &engine] {
        while (QLocalSocket* c = instanceServer.nextPendingConnection()) c->deleteLater();
        applog::write(QStringLiteral("a second copy was started: this one comes forward"));
        for (QWindow* w : QGuiApplication::allWindows())
            if (w->objectName() == QLatin1String("gameWindow") && w->isVisible()) {
                QMetaObject::invokeMethod(w, "bringForward");
                return;
            }
        if (!engine.rootObjects().isEmpty())
            QMetaObject::invokeMethod(engine.rootObjects().first(), "comeForward");
    });
    engine.rootContext()->setContextProperty("upnp", &upnp);
    engine.rootContext()->setContextProperty("appSettings", &settings);
    engine.rootContext()->setContextProperty("input", &input);
    engine.rootContext()->setContextProperty("emu", &session);
    engine.rootContext()->setContextProperty("training", &training);
    engine.rootContext()->setContextProperty("library", &library);
    engine.rootContext()->setContextProperty("online", &online);
    engine.rootContext()->setContextProperty("updater", &updater);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("MKArcade", "Main");

    if (shotAt >= 0 && !engine.rootObjects().isEmpty()) {
        auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        const QStringList size = arg("--size", realWindow ? QString() : QStringLiteral("1600x900")).split('x');
        if (win && size.size() == 2)
            win->resize(size[0].toInt(), size[1].toInt());
        const QString out = arg("--shot", "shot.png");
        // the game's own window (GameWindow.qml), when there is one on screen
        auto gameWindow = [win]() -> QQuickWindow* {
            for (QWindow* w : QGuiApplication::allWindows())
                if (w != win && w->objectName() == QLatin1String("gameWindow") && w->isVisible())
                    return qobject_cast<QQuickWindow*>(w);
            return nullptr;
        };
        auto describe = [](QQuickWindow* w, const QString& what) {
            static const char* const kinds[] = {"hidden", "automatic", "windowed", "minimized", "maximized",
                                                "full screen"};
            const QRect g = w->geometry(), f = w->frameGeometry();
            const QRect s = w->screen() ? w->screen()->geometry() : QRect();
            fprintf(stdout, "%s: %s, %d,%d %dx%d (frame %d,%d %dx%d), screen %d,%d %dx%d%s\n", qPrintable(what),
                    w->isVisible() ? kinds[w->visibility()] : "closed", g.x(), g.y(), g.width(), g.height(), f.x(),
                    f.y(), f.width(), f.height(), s.x(), s.y(), s.width(), s.height(),
                    w->isActive() ? ", ACTIVE" : "");
            fflush(stdout);
        };
        // a picture of the launcher, and of the game's window while there is one, with each one's state
        auto state = [win, gameWindow, describe](const QString& picture) {
            describe(win, picture);
            if (QQuickWindow* g = gameWindow()) {
                const QFileInfo fi(picture);
                const QString name = fi.completeBaseName() + QStringLiteral("-game.") + fi.suffix();
                describe(g, name);
            }
        };
        auto save = [win, gameWindow](const QString& file) {
            win->grabWindow().save(file);
            if (QQuickWindow* g = gameWindow()) {
                const QFileInfo fi(file);
                g->grabWindow().save(fi.path() + '/' + fi.completeBaseName() + QStringLiteral("-game.") + fi.suffix());
            }
        };
        // steps: menu buttons (accept, down...), "wait:<ms>", keys a player presses in a game ("key:enter", "key:u":
        // pressed for a tenth of a second, as the keyboard would; "hold:esc:1200" held that long; "key:esc" the pause menu; "key:f11" switches full
        // screen as F11 does; "key:altenter" is Alt+Enter as the keyboard gives it to the window the player is in),
        // "type:<text>" (typed into the on-screen keyboard, as a keyboard does) and
        // "snap:<name>" (a picture now, out-<name>.png beside the last one), "focus:launcher" and "focus:game" (that
        // window is brought forward and made the active one, as Alt+Tab would; both windows' states are printed), and the
        // mouse, in the window's own pixels, as real QMouseEvents and QWheelEvents sent to the window: "move:x,y",
        // "click:x,y" (the pointer moves there, then a press and a release), "rclick:x,y", "mdown:x,y" and "mup:x,y" (a
        // press held across a wait:, as MATCH FOUND's decline wants), "wheel:x,y,n" (n notches, positive up); a g in front
        // ("gclick:x,y") is for the game's window
        // (a comma before a digit belongs to a mouse step's x,y)
        const QStringList steps = arg("--nav", "").split(QRegularExpression(QStringLiteral(",(?!-?\\d)")), Qt::SkipEmptyParts);
        const int wait = arg("--wait", "4000").toInt();
        static const QMap<QString, int> keys = {{"enter", Qt::Key_Return}, {"u", Qt::Key_U}, {"j", Qt::Key_J},
                                                {"i", Qt::Key_I}, {"left", Qt::Key_Left}, {"right", Qt::Key_Right},
                                                {"up", Qt::Key_Up}, {"down", Qt::Key_Down},
                                                {"esc", Qt::Key_Escape}};
        // the mouse's events go through a queue that runs what is due in the order it was due: Qt runs timers that fell due
        // together (after a slow picture) in no order, and a release must not come before its press
        struct MouseDue {
            qint64 at;
            std::function<void()> run;
        };
        struct MouseQueue {
            std::vector<MouseDue> due;
        };
        auto mouseQueue = std::make_shared<MouseQueue>();
        auto post = [mouseQueue, win](int at, std::function<void()> run) {
            mouseQueue->due.push_back({at, std::move(run)});
            QTimer::singleShot(at, win, [mouseQueue, at] {
                auto& q = *mouseQueue;
                std::stable_sort(q.due.begin(), q.due.end(), [](const MouseDue& a, const MouseDue& b) { return a.at < b.at; });
                while (!q.due.empty() && q.due.front().at <= at) {
                    auto run = std::move(q.due.front().run);
                    q.due.erase(q.due.begin());
                    run();
                }
            });
        };
        int t = wait;
        for (const QString& s : steps) {
            if (s.startsWith(QLatin1String("wait:"))) {
                t += s.mid(5).toInt();
                continue;
            }
            if (s.startsWith(QLatin1String("snap:"))) {
                const QFileInfo fi(out);
                const QString file = fi.path() + '/' + fi.completeBaseName() + '-' + s.mid(5) + ".png";
                QTimer::singleShot(t, Qt::PreciseTimer, win, [file, state, save] {
                    save(file);
                    state(QFileInfo(file).fileName());
                });
                t += 300;  // the picture before the next step
                continue;
            }
            if (s.startsWith(QLatin1String("focus:"))) {
                const bool toGame = s.mid(6) == QLatin1String("game");
                QTimer::singleShot(t, Qt::PreciseTimer, win, [win, toGame, gameWindow, describe] {
                    QQuickWindow* g = gameWindow();
                    QQuickWindow* to = toGame ? g : win;
                    if (to) {
                        if (to->visibility() == QWindow::Minimized)
                            to->showNormal();
                        to->raise();
                        to->requestActivate();
                    }
                    // the state once the switch has happened
                    QTimer::singleShot(400, win, [win, toGame, gameWindow, describe] {
                        fprintf(stdout, "focus:%s\n", toGame ? "game" : "launcher");
                        describe(win, QStringLiteral("  launcher"));
                        if (QQuickWindow* g = gameWindow())
                            describe(g, QStringLiteral("  game"));
                        else
                            fprintf(stdout, "  game: no window\n");
                    });
                });
                t += 900;
                continue;
            }
            // the mouse: [g]move|click|rclick|mdown|mup|wheel : x , y [, n]
            static const QRegularExpression mouseStep(QStringLiteral("^(g?)(move|click|rclick|mdown|mup|wheel):(-?\\d+),(-?\\d+)(?:,(-?\\d+))?$"));
            const QRegularExpressionMatch mm = mouseStep.match(s);
            if (mm.hasMatch()) {
                const bool toGame = !mm.captured(1).isEmpty();
                const QString what = mm.captured(2);
                const QPointF at(mm.captured(3).toInt(), mm.captured(4).toInt());
                const int n = mm.captured(5).isEmpty() ? 1 : mm.captured(5).toInt();
                auto target = [win, gameWindow, toGame]() -> QQuickWindow* { return toGame ? gameWindow() : win; };
                auto mouse = [target, at](QEvent::Type type, Qt::MouseButton button, Qt::MouseButtons down) {
                    if (QQuickWindow* w = target()) {
                        QMouseEvent e(type, at, w->mapToGlobal(at), button, down, Qt::NoModifier);
                        QCoreApplication::sendEvent(w, &e);
                    }
                };
                post(t, [mouse] { mouse(QEvent::MouseMove, Qt::NoButton, Qt::NoButton); });
                if (what == QLatin1String("click") || what == QLatin1String("rclick")) {
                    const Qt::MouseButton b = what == QLatin1String("click") ? Qt::LeftButton : Qt::RightButton;
                    post(t + 150, [mouse, b] { mouse(QEvent::MouseButtonPress, b, b); });
                    post(t + 250, [mouse, b] { mouse(QEvent::MouseButtonRelease, b, Qt::NoButton); });
                } else if (what == QLatin1String("mdown")) {
                    post(t + 150, [mouse] { mouse(QEvent::MouseButtonPress, Qt::LeftButton, Qt::LeftButton); });
                } else if (what == QLatin1String("mup")) {
                    post(t + 150, [mouse] { mouse(QEvent::MouseButtonRelease, Qt::LeftButton, Qt::NoButton); });
                } else if (what == QLatin1String("wheel")) {
                    post(t + 150, [target, at, n] {
                        if (QQuickWindow* w = target()) {
                            QWheelEvent e(at, w->mapToGlobal(at), QPoint(), QPoint(0, 120 * n), Qt::NoButton,
                                          Qt::NoModifier, Qt::NoScrollPhase, false);
                            QCoreApplication::sendEvent(w, &e);
                        }
                    });
                }
                t += 700;
                continue;
            }
            if (s.startsWith(QLatin1String("type:"))) {
                const QString text = s.mid(5);
                QTimer::singleShot(t, Qt::PreciseTimer, win, [win, text] {
                    QObject* osk = win->findChild<QObject*>(QStringLiteral("osk"));
                    for (const QChar c : text)
                        if (osk)
                            QMetaObject::invokeMethod(osk, "typed", Q_ARG(QVariant, QVariant(QString(c))),
                                                      Q_ARG(QVariant, QVariant(0)));
                });
            } else if (s == QLatin1String("key:f11")) {
                // F11 switches the window the player is in: the game's while it has focus, else the launcher's
                QTimer::singleShot(t, Qt::PreciseTimer, win, [win, gameWindow] {
                    QQuickWindow* g = gameWindow();
                    QMetaObject::invokeMethod(g && g->isActive() ? static_cast<QObject*>(g) : win, "toggleFullScreen");
                });
            } else if (s == QLatin1String("key:altenter")) {
                // Alt+Enter, as the keyboard gives it, to the window the player is in (its own keys decide)
                QTimer::singleShot(t, Qt::PreciseTimer, win, [win, gameWindow] {
                    QQuickWindow* g = gameWindow();
                    QWindow* to = g && g->isActive() ? static_cast<QWindow*>(g) : win;
                    QKeyEvent down(QEvent::KeyPress, Qt::Key_Return, Qt::AltModifier);
                    QKeyEvent up(QEvent::KeyRelease, Qt::Key_Return, Qt::AltModifier);
                    QCoreApplication::sendEvent(to, &down);
                    QCoreApplication::sendEvent(to, &up);
                });
            } else if (s.startsWith(QLatin1String("hold:"))) {
                // "hold:<key>:<ms>": the key down and held that long, as a keyboard repeats it, then let go
                const QStringList p = s.mid(5).split(':');
                const int key = keys.value(p.value(0), 0);
                const int ms = p.value(1).toInt();
                QTimer::singleShot(t, Qt::PreciseTimer, &input, [&input, key] { input.keyEvent(key, true, false); });
                for (int r = 500; r < ms; r += 33)
                    QTimer::singleShot(t + r, Qt::PreciseTimer, &input, [&input, key] { input.keyEvent(key, true, true); });
                QTimer::singleShot(t + ms, Qt::PreciseTimer, &input, [&input, key] { input.keyEvent(key, false, false); });
                t += ms;
            } else if (s.startsWith(QLatin1String("key:"))) {
                const int key = keys.value(s.mid(4), 0);
                QTimer::singleShot(t, Qt::PreciseTimer, &input, [&input, key] { input.keyEvent(key, true, false); });
                QTimer::singleShot(t + 100, Qt::PreciseTimer, &input, [&input, key] { input.keyEvent(key, false, false); });
            } else {
                QTimer::singleShot(t, Qt::PreciseTimer, &input, [&input, s] { emit input.nav(s); });
            }
            t += 700;
        }
        QTimer::singleShot(t + wait, Qt::PreciseTimer, &app, [win, out, state, save, &session] {
            save(out);
            state(QFileInfo(out).fileName());
            QImage frame;
            quint64 serial = 0;
            if (session.frames()->take(frame, serial))
                frame.save(out + ".frame.png");
            QMetaObject::invokeMethod(win, "quitApp");  // as QUIT does: the game's window lets it through
        });
    }
    const int rc = app.exec();
    session.stop();
    return rc;
}
