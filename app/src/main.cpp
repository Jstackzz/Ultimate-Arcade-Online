// Ultimate Arcade Online (MK Arcade Online up to 0.1.2): the arcade Mortal Kombat games (MK1, MK2, MK3, UMK3) from the
// player's own ROM sets, controller-driven. Two programs: this one, the launcher (the menus, the online client, the
// screens' previews), and UltimateArcadeGame.exe (game/main.cpp), which it starts to play each game in a window and
// process of its own (GameHost.h), so a stream can capture the game alone.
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
//                                      run meter into log every 300 frames; its last line is RESULT ok or FAILED.
//                                      Its frames run ahead as the player's setting says (runahead=0-3 to choose),
//                                      undrawn: the log is the same either way
//   UltimateArcade.exe --runahead-test set=umk3 mode=arcade|versus|training frames=3000 [ahead=0,1,2,3] [paced=0]
//                [log=<file>] [roms=<folder>]
//                                      without a window or sound: local play by a script (both players' inputs from
//                                      the frame number) once per run-ahead, from the same start (MKA_TEST_SEED makes
//                                      the stages the same too); prints what a tick costs (the real frame, the save,
//                                      a frame run ahead, the load, ticks late) and checks each run against the one
//                                      without: the same sound every frame, the same state every 300 frames, and on
//                                      ticks whose inputs stayed the same the picture of the real frame N on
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
//                [lobby=host duel=1]                   the host's lobby is a private match (one on one, a series)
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
//                [report_after=<seconds>] [window=1]   F3 reports: that long into each match the game makes one, as
//                                      F3 in its window, and the launcher sends it ("report: Report sent, thank
//                                      you."); window=1 gives the game its window (as the settings place it), so the
//                                      report has a picture of it. MKA_TEST_CRASH=game crashes the game at its 300th
//                                      frame shown: its crash note goes to the server ("crash note" in online.log)
//   UltimateArcade.exe --input-test [steps]
//                                      InputHub under a script, with virtual controllers and no window: what every
//                                      button, trigger and key gives the games and the menus is printed, and the
//                                      remapping is exercised (InputTest.cpp lists the steps)
#include "FoundSound.h"
#include "CrashNote.h"
#include "GameHost.h"
#include "GameSession.h"
#include "GameView.h"
#include "InputHub.h"
#include "InputTest.h"
#include "KeepAwake.h"
#include "Library.h"
#include "Settings.h"
#include "TestModes.h"
#include "TestPad.h"
#include "Training.h"
#include "Updater.h"
#include "online/AppPaths.h"
#include "online/OnlineHub.h"
#include "online/ReportSender.h"
#include "online/Upnp.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QJsonObject>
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

#include <windows.h>

static int OnlineTest(QGuiApplication& app, const QStringList& args)
{
    QMap<QString, QString> kv;
    for (const QString& a : args)
        if (a.contains('='))
            kv[a.section('=', 0, 0)] = a.section('=', 1);
    Settings settings;
    crashnote::setDataDir(settings.dataDir());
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
    // the games play in the game's own process, without a window there (--headless; window=1: with one, as the
    // settings place it), by script
    GameHost host(&settings);
    QStringList gameArgs{QStringLiteral("autoplay=") + kv.value("autoplay", "idle")};
    if (kv.value("window") != QLatin1String("1"))
        gameArgs << QStringLiteral("--headless");
    if (kv.contains("hashlog"))
        gameArgs << QStringLiteral("hashlog=") + kv.value("hashlog");
    if (kv.contains("roms"))
        gameArgs << QStringLiteral("--roms") << kv.value("roms");
    host.setGameArgs(gameArgs);
    int rc = 2;
    {
        OnlineHub hub;
        host.setOnline(&hub);
        // the PC kept awake as the app does (KeepAwake.h; its switches are in online.log)
        KeepAwake keepAwake([&host, &hub] {
            if (host.open())
                return QStringLiteral("a game's window is open");
            const QString phase = hub.phase();
            return phase.isEmpty() || phase == QLatin1String("idle") ? QString() : QStringLiteral("online: ") + phase;
        });
        QObject::connect(&host, &GameHost::windowChanged, &keepAwake, &KeepAwake::update);
        QObject::connect(&hub, &OnlineHub::matchChanged, &keepAwake, &KeepAwake::update);
        // crash notes and F3 reports, as the app sends them (ReportSender.h)
        ReportSender reports(hub.server(), &settings);
        QObject::connect(&hub, &OnlineHub::signedIn, &reports, &ReportSender::sendCrashNote);
        QObject::connect(&host, &GameHost::crashed, &reports,
                         [&reports] { QTimer::singleShot(500, &reports, &ReportSender::sendCrashNote); });
        QObject::connect(&reports, &ReportSender::notice, &app, [&](const QString& t) { out(QStringLiteral("report: ") + t); });
        // leave_after=N: N seconds into a match its player leaves it (the pause menu's LEAVE MATCH), as Online
        // Practice ends. report_after=N: N seconds into each match the game makes an F3 report (as F3 in its window)
        const int leaveAfter = kv.value("leave_after", "0").toInt();
        const int reportAfter = kv.value("report_after", "0").toInt();
        QObject::connect(&host, &GameHost::message, &hub, [&](const QJsonObject& m) {
            if (m.value(QStringLiteral("t")).toString() == QLatin1String("report"))
                reports.fromGame(m);
            if (m.value(QStringLiteral("t")).toString() != QLatin1String("status"))
                return;
            const QString line = m.value(QStringLiteral("line")).toString();
            out(QStringLiteral("game: ") + line);
            if (reportAfter > 0 && line.startsWith(QLatin1String("in_match")))
                QTimer::singleShot(reportAfter * 1000, &hub, [&] {
                    out(QStringLiteral("test: F3"));
                    host.send({{QStringLiteral("t"), QStringLiteral("report")}});
                });
            if (leaveAfter > 0 && line.startsWith(QLatin1String("in_match")))
                QTimer::singleShot(leaveAfter * 1000, &hub, [&] {
                    out(QStringLiteral("test: leaving the match"));
                    hub.standDown();
                    host.stopGame();
                });
        });
        QObject::connect(&host, &GameHost::crashed, &app, [&](const QString& why) { out(QStringLiteral("game: ") + why); });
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
        hub.setTestDuel(kv.value("duel") == "1");
        hub.setTournamentTest(kv.value("tour"), kv.value("size", "8").toInt(), kv.value("double") == "1",
                              kv.value("start", "0").toInt(), kv.value("expect_place", "0").toInt(),
                              kv.value("codefile"), kv.value("tourwatch") == "1");
        hub.setTestAccept(kv.value("accept", "1") != "0");
        hub.runTest(kv.value("name"), kv.value("pass"), kv.value("game", "umk3"), kv.value("ranked") == "1",
                    kv.value("matches", "1").toInt(), kv.value("lobby"), kv.value("mode", "kombat"),
                    kv.value("codefile"));
        rc = app.exec();
    }
    host.shutdown();
    return rc;
}

int main(int argc, char* argv[])
{
    crashnote::install("launcher");  // first: a crash from here on leaves a note (CrashNote.h)
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Ultimate Arcade Online"));
    app.setOrganizationName(QString());

    const QStringList args = app.arguments();
    if (args.contains(QStringLiteral("--net-test")))
        return NetTest(app, args);
    if (args.contains(QStringLiteral("--training-test")))
        return TrainingTest(app, args);
    if (args.contains(QStringLiteral("--runahead-test")))
        return RunAheadTest(app, args);
    if (args.contains(QStringLiteral("--online-test")))
        return OnlineTest(app, args);
    if (args.contains(QStringLiteral("--input-test")))
        return InputTest(app, args);
    if (args.contains(QStringLiteral("--update-selftest")))
        return Updater::selfTest();

    QFont font(QStringLiteral("Bahnschrift"));
    font.setPixelSize(18);
    app.setFont(font);

    // development: --latency-test set=umk3 [presses=10] [out=<csv>] [fullscreen=1] [runahead=0-3, else the setting's]:
    // Arcade on that game from the launcher, as a player starts it; the game's process (UltimateArcadeGame.exe) runs
    // the probe on its window, 1600x900 (or full screen) and kept on top, with a virtual controller pressed by a
    // script, and prints how long each press took to reach the screen (LatencyProbe.h); then the app quits. The PC's
    // own controllers are left out
    QMap<QString, QString> probeArgs;
    const bool probe = args.contains(QStringLiteral("--latency-test"));
    if (probe)
        for (const QString& a : args)
            if (a.contains('='))
                probeArgs[a.section('=', 0, 0)] = a.section('=', 1);
    const bool probeFull = probe && probeArgs.value("fullscreen") == QLatin1String("1");
    // development: --vpad, a virtual controller in each program in place of the PC's (TestPad.h), pressed by --shot's
    // vpad: steps
    const bool vpad = args.contains(QStringLiteral("--vpad"));
    if (vpad || probe)
        TestPad::disableRealPads();

    Settings settings;
    crashnote::setDataDir(settings.dataDir());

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
    TestPad pad;
    if (vpad)
        pad.attach();
    Training training(&settings);
    GameSession session(&input);  // the launcher's own: its screens' previews (attract mode) only
    Library library(&settings);
    GameHost gameHost(&settings);  // the game's process (GameHost.h); it outlives the hub, whose matches use it
    OnlineHub online;
    gameHost.setOnline(&online);
    // the chime of a match found (once for each, here and never in the game's program); a test is silent
    FoundSound foundSound(&settings, args.contains(QStringLiteral("--shot")) || probe || qEnvironmentVariableIsSet("MKA_NO_SOUND"));
    QObject::connect(&online, &OnlineHub::matchFound, &foundSound, &FoundSound::play);
    // the PC and its screen stay awake while a game's window is open or the online client is busy (a search, a match,
    // a match watched); not for the previews behind the menus. The launcher's main thread holds the request, for both
    // programs (KeepAwake.h)
    KeepAwake keepAwake([&gameHost, &online] {
        if (gameHost.open())
            return QStringLiteral("a game's window is open");
        const QString phase = online.phase();
        return phase.isEmpty() || phase == QLatin1String("idle") ? QString() : QStringLiteral("online: ") + phase;
    });
    QObject::connect(&gameHost, &GameHost::windowChanged, &keepAwake, &KeepAwake::update);
    QObject::connect(&online, &OnlineHub::matchChanged, &keepAwake, &KeepAwake::update);
    // crash notes and F3 reports to the server once signed in (ReportSender.h); their toasts are the hub's
    ReportSender reports(online.server(), &settings);
    QObject::connect(&online, &OnlineHub::signedIn, &reports, &ReportSender::sendCrashNote);
    QObject::connect(&gameHost, &GameHost::crashed, &reports,
                     [&reports] { QTimer::singleShot(500, &reports, &ReportSender::sendCrashNote); });
    QObject::connect(&gameHost, &GameHost::message, &reports, [&reports](const QJsonObject& m) {
        if (m.value(QStringLiteral("t")).toString() == QLatin1String("report"))
            reports.fromGame(m);
    });
    QObject::connect(&reports, &ReportSender::notice, &online, &OnlineHub::notice);
    reports.setInfo([&online] {
        return QStringList{QStringLiteral("online: %1, %2").arg(online.state(), online.phase())};
    });
    Updater updater;   // asks GitHub for a newer release once, quietly; the menus offer it (UpdatePrompt.qml)
    // a change of controls (Settings, CONTROLS) goes to the game's process as the other settings do
    QObject::connect(&input, &InputHub::bindingsChanged, &gameHost, [&gameHost] {
        if (gameHost.running())
            gameHost.send({{QStringLiteral("t"), QStringLiteral("settings")}});
    });

    qmlRegisterType<GameView>("MKArcade.Native", 1, 0, "GameView");
    qmlRegisterUncreatableType<GameSession>("MKArcade.Native", 1, 0, "GameSession", "use the session object");

    // development: --shot out.png [--nav accept,right,down] [--wait 4000] [--size 1920x1080] [--real-window]: press
    // those buttons one by one, save the launcher's window as a picture and quit (looking at a screen without a
    // person). The launcher and the game's window stay windows of --size (1600x900), and the player's window places
    // are left as they are; with --real-window the windows are as a player has them instead (the display settings,
    // so games full screen; their places from last time, kept for the next; --size only when given), to check the
    // display. Each picture prints the window's state: windowed, maximized or full screen, its place and size, its
    // screen's, and whether it is the active window. While a game is open its window is saved too, as
    // <picture>-game.png, by the game's process (the steps for the game's window go there: GameLink::runStep)
    const int shotAt = args.indexOf(QStringLiteral("--shot"));
    const bool realWindow = args.contains(QStringLiteral("--real-window"));
    auto arg = [&](const char* name, const QString& fallback) {
        const int i = args.indexOf(QLatin1String(name));
        return i >= 0 && i + 1 < args.size() ? args.at(i + 1) : fallback;
    };
    QStringList gameArgs;
    if ((shotAt >= 0 && !realWindow) || (probe && !probeFull)) {
        settings.overrideFullscreen(false);
        const QString size = arg("--size", QStringLiteral("1600x900"));
        const QStringList wh = size.split('x');
        if (wh.size() == 2)
            settings.overrideGameSize(QSize(wh[0].toInt(), wh[1].toInt()));
        gameArgs << QStringLiteral("--windowed") << size;
    }
    if (vpad)
        gameArgs << QStringLiteral("--vpad");
    if (probe) {
        gameArgs << QStringLiteral("--latency-test");
        for (const char* key : {"set", "presses", "out", "runahead"})
            if (probeArgs.contains(key))
                gameArgs << QString::fromLatin1(key) + '=' + probeArgs.value(key);
    }
    gameHost.setGameArgs(gameArgs);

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
    QObject::connect(&instanceServer, &QLocalServer::newConnection, &app, [&instanceServer, &engine, &gameHost] {
        while (QLocalSocket* c = instanceServer.nextPendingConnection()) c->deleteLater();
        applog::write(QStringLiteral("a second copy was started: this one comes forward"));
        if (gameHost.open()) {  // the game's window is in the game's process (GameHost.h)
            gameHost.bringForward();
            return;
        }
        if (!engine.rootObjects().isEmpty())
            QMetaObject::invokeMethod(engine.rootObjects().first(), "comeForward");
    });
    engine.rootContext()->setContextProperty("upnp", &upnp);
    engine.rootContext()->setContextProperty("appSettings", &settings);
    engine.rootContext()->setContextProperty("input", &input);
    engine.rootContext()->setContextProperty("emu", &session);
    engine.rootContext()->setContextProperty("gameHost", &gameHost);
    engine.rootContext()->setContextProperty("training", &training);
    engine.rootContext()->setContextProperty("library", &library);
    engine.rootContext()->setContextProperty("online", &online);
    engine.rootContext()->setContextProperty("updater", &updater);
    engine.rootContext()->setContextProperty("reports", &reports);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("MKArcade", "Main");
    if (!engine.rootObjects().isEmpty())
        reports.setWindow(qobject_cast<QQuickWindow*>(engine.rootObjects().first()));
    crashnote::armMainCrash();  // tests: MKA_TEST_CRASH=launcher-main

    // tests: what the game's process prints comes out with the launcher's lines (its output is the launcher's)
    if (probe && !engine.rootObjects().isEmpty()) {
        auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        if (!probeFull)
            win->resize(1600, 900);
        settings.setVolume(0);
        QObject::connect(&gameHost, &GameHost::message, win, [win](const QJsonObject& m) {
            if (m.value(QStringLiteral("t")).toString() == QLatin1String("testDone"))
                QTimer::singleShot(300, win, [win] { QMetaObject::invokeMethod(win, "quitApp"); });
        });
        QObject::connect(&gameHost, &GameHost::crashed, win, [win](const QString& why) {
            fprintf(stdout, "latency: %s\n", qPrintable(why));
            QMetaObject::invokeMethod(win, "quitApp");
        });
        const QString set = probeArgs.value("set", "umk3");
        // the launcher in front and active, as a player has it when they choose a mode: a test started from the
        // background may not take the foreground, so it joins the foreground window's input for a moment (the window
        // that was in front gets it back at the end). Started from the launcher in front, the game's window comes up
        // in front too
        static HWND before = nullptr;
        QTimer::singleShot(800, win, [win] {
            const HWND hwnd = reinterpret_cast<HWND>(win->winId());
            before = GetForegroundWindow();
            const DWORD fgThread = before ? GetWindowThreadProcessId(before, nullptr) : 0;
            const DWORD me = GetCurrentThreadId();
            if (fgThread && fgThread != me)
                AttachThreadInput(me, fgThread, TRUE);
            SetForegroundWindow(hwnd);
            SetFocus(hwnd);
            if (fgThread && fgThread != me)
                AttachThreadInput(me, fgThread, FALSE);
        });
        QObject::connect(&app, &QCoreApplication::aboutToQuit, [] {
            if (before && IsWindow(before))
                SetForegroundWindow(before);
        });
        QTimer::singleShot(1500, win, [win, set] {
            QMetaObject::invokeMethod(win, "startGame", Q_ARG(QVariant, QVariant(set)),
                                      Q_ARG(QVariant, QVariant(QStringLiteral("arcade"))));
        });
    }
    if (shotAt >= 0 && !engine.rootObjects().isEmpty()) {
        auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        const QStringList size = arg("--size", realWindow ? QString() : QStringLiteral("1600x900")).split('x');
        if (win && size.size() == 2)
            win->resize(size[0].toInt(), size[1].toInt());
        const QString out = arg("--shot", "shot.png");
        GameHost* host = &gameHost;
        // a step for the game's window, run there (GameLink::runStep)
        auto toGame = [host](const QString& step) {
            host->send({{QStringLiteral("t"), QStringLiteral("test")}, {QStringLiteral("step"), step}});
        };
        // the window the player is in: the game's while it is open and active (as the keyboard and a controller
        // would go there), else the launcher's
        auto inGame = [host] { return host->open() && host->active(); };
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
        // a picture of the launcher, and of the game's window while there is one (the game's process saves it and
        // prints its state)
        auto save = [win, host, describe](const QString& file, bool frame) {
            win->grabWindow().save(file);
            describe(win, QFileInfo(file).fileName());
            if (host->running()) {
                const QFileInfo fi(file);
                host->send({{QStringLiteral("t"), QStringLiteral("shot")},
                            {QStringLiteral("file"), fi.path() + '/' + fi.completeBaseName() + QStringLiteral("-game.") +
                                                         fi.suffix()},
                            {QStringLiteral("frame"), frame}});
            }
        };
        // steps: menu buttons (accept, down...), "wait:<ms>", keys a player presses in a game ("key:enter", "key:u":
        // pressed for a tenth of a second, as the keyboard would; "hold:esc:1200" held that long; "key:esc" the pause menu; "key:f11" switches full
        // screen as F11 does; "key:altenter" is Alt+Enter, "key:f3" F3 (a report), as the keyboard gives them to the
        // window the player is in),
        // "type:<text>" (typed into the on-screen keyboard, as a keyboard does) and
        // "snap:<name>" (a picture now, out-<name>.png beside the last one), "focus:launcher" and "focus:game" (that
        // window is brought forward and made the active one, as Alt+Tab would; both windows' states are printed), "close:game"
        // (the game's window closed as its X does), and the
        // mouse, in the window's own pixels, as real QMouseEvents and QWheelEvents sent to the window: "move:x,y",
        // "click:x,y" (the pointer moves there, then a press and a release), "rclick:x,y", "mdown:x,y" and "mup:x,y" (a
        // press held across a wait:, as MATCH FOUND's decline wants), "wheel:x,y,n" (n notches, positive up); a g in front
        // ("gclick:x,y") is for the game's window. With --vpad, "vpad:<button>[:ms]" presses the virtual controller in
        // both programs at once, as a real one is seen by both (MKA_INPUT_LOG=1 prints what each made of it)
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
                QTimer::singleShot(t, Qt::PreciseTimer, win, [file, save] { save(file, false); });
                t += 300;  // the picture before the next step
                continue;
            }
            if (s == QLatin1String("close:game")) {  // the game's window closed as its X does
                QTimer::singleShot(t, Qt::PreciseTimer, win, [toGame] { toGame(QStringLiteral("close")); });
                t += 700;
                continue;
            }
            if (s.startsWith(QLatin1String("focus:"))) {
                const bool game = s.mid(6) == QLatin1String("game");
                QTimer::singleShot(t, Qt::PreciseTimer, win, [win, game, host, toGame] {
                    if (game) {
                        host->bringForward();
                        toGame(QStringLiteral("front"));  // and in front for real, as the player's Alt+Tab puts it
                    } else {
                        if (win->visibility() == QWindow::Minimized)
                            win->showNormal();
                        win->raise();
                        win->requestActivate();
                        TestPad::bringToFront(win);  // in front for real, as the player's Alt+Tab puts it
                    }
                    // the state once the switch has happened
                    QTimer::singleShot(400, win, [win, game, host] {
                        fprintf(stdout, "focus:%s\n", game ? "game" : "launcher");
                        const QRect g = win->geometry();
                        fprintf(stdout, "  launcher: %d,%d %dx%d%s\n", g.x(), g.y(), g.width(), g.height(),
                                win->isActive() ? ", ACTIVE" : "");
                        fflush(stdout);
                        host->send({{QStringLiteral("t"), QStringLiteral("test")},
                                    {QStringLiteral("step"), QStringLiteral("describe:  game")}});
                    });
                });
                t += 900;
                continue;
            }
            // the mouse: [g]move|click|rclick|mdown|mup|wheel : x , y [, n]
            static const QRegularExpression mouseStep(QStringLiteral("^(g?)(move|click|rclick|mdown|mup|wheel):(-?\\d+),(-?\\d+)(?:,(-?\\d+))?$"));
            const QRegularExpressionMatch mm = mouseStep.match(s);
            if (mm.hasMatch()) {
                if (!mm.captured(1).isEmpty()) {  // the game's window: its process runs the step
                    const QString step = s.mid(1);
                    QTimer::singleShot(t, Qt::PreciseTimer, win, [toGame, step] { toGame(step); });
                    t += 700;
                    continue;
                }
                const QString what = mm.captured(2);
                const QPointF at(mm.captured(3).toInt(), mm.captured(4).toInt());
                const int n = mm.captured(5).isEmpty() ? 1 : mm.captured(5).toInt();
                auto mouse = [win, at](QEvent::Type type, Qt::MouseButton button, Qt::MouseButtons down) {
                    QMouseEvent e(type, at, win->mapToGlobal(at), button, down, Qt::NoModifier);
                    QCoreApplication::sendEvent(win, &e);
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
                    post(t + 150, [win, at, n] {
                        QWheelEvent e(at, win->mapToGlobal(at), QPoint(), QPoint(0, 120 * n), Qt::NoButton,
                                      Qt::NoModifier, Qt::NoScrollPhase, false);
                        QCoreApplication::sendEvent(win, &e);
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
            } else if (s.startsWith(QLatin1String("vpad:"))) {
                // one press seen by both programs, as a real controller's is
                const QString button = s.mid(5);
                QTimer::singleShot(t, Qt::PreciseTimer, win, [&pad, toGame, button] {
                    pad.press(button);
                    toGame(QStringLiteral("vpad:") + button);
                });
            } else if (s == QLatin1String("key:f11")) {
                // F11 switches the window the player is in: the game's while it has focus, else the launcher's
                QTimer::singleShot(t, Qt::PreciseTimer, win, [win, inGame, toGame] {
                    if (inGame())
                        toGame(QStringLiteral("f11"));
                    else
                        QMetaObject::invokeMethod(win, "toggleFullScreen");
                });
            } else if (s == QLatin1String("key:altenter") || s == QLatin1String("key:f3")) {
                // Alt+Enter, or F3 (a report), as the keyboard gives it, to the window the player is in (its own keys
                // decide)
                const bool f3 = s == QLatin1String("key:f3");
                QTimer::singleShot(t, Qt::PreciseTimer, win, [win, inGame, toGame, f3] {
                    if (inGame()) {
                        toGame(f3 ? QStringLiteral("f3") : QStringLiteral("altenter"));
                        return;
                    }
                    const int key = f3 ? Qt::Key_F3 : Qt::Key_Return;
                    const Qt::KeyboardModifiers mods = f3 ? Qt::NoModifier : Qt::AltModifier;
                    QKeyEvent down(QEvent::KeyPress, key, mods);
                    QKeyEvent up(QEvent::KeyRelease, key, mods);
                    QCoreApplication::sendEvent(win, &down);
                    QCoreApplication::sendEvent(win, &up);
                });
            } else if (s.startsWith(QLatin1String("hold:"))) {
                // "hold:<key>:<ms>": the key down and held that long, as a keyboard repeats it, then let go
                const QStringList p = s.mid(5).split(':');
                const int key = keys.value(p.value(0), 0);
                const int ms = p.value(1).toInt();
                QTimer::singleShot(t, Qt::PreciseTimer, &input, [&input, key, ms, s, inGame, toGame] {
                    if (inGame()) {
                        toGame(s);
                        return;
                    }
                    input.keyEvent(key, true, false);
                    for (int r = 500; r < ms; r += 33)
                        QTimer::singleShot(r, Qt::PreciseTimer, &input, [&input, key] { input.keyEvent(key, true, true); });
                    QTimer::singleShot(ms, Qt::PreciseTimer, &input, [&input, key] { input.keyEvent(key, false, false); });
                });
                t += ms;
            } else if (s.startsWith(QLatin1String("key:"))) {
                const int key = keys.value(s.mid(4), 0);
                QTimer::singleShot(t, Qt::PreciseTimer, &input, [&input, key, s, inGame, toGame] {
                    if (inGame()) {
                        toGame(s);
                        return;
                    }
                    input.keyEvent(key, true, false);
                    QTimer::singleShot(100, Qt::PreciseTimer, &input, [&input, key] { input.keyEvent(key, false, false); });
                });
            } else {
                QTimer::singleShot(t, Qt::PreciseTimer, &input, [&input, s, inGame, toGame] {
                    if (inGame())
                        toGame(QStringLiteral("nav:") + s);
                    else
                        emit input.nav(s);
                });
            }
            t += 700;
        }
        QTimer::singleShot(t + wait, Qt::PreciseTimer, &app, [win, out, save, host] {
            save(out, true);
            // the game's picture is saved by its process: the app quits once it has said so (or soon anyway)
            auto quit = [win] { QMetaObject::invokeMethod(win, "quitApp"); };
            if (!host->running()) {
                quit();
                return;
            }
            QObject::connect(host, &GameHost::message, win, [quit](const QJsonObject& m) {
                if (m.value(QStringLiteral("t")).toString() == QLatin1String("shot"))
                    QTimer::singleShot(100, quit);
            });
            QTimer::singleShot(4000, win, quit);
        });
    }
    const int rc = app.exec();
    session.stop();
    return rc;
}
