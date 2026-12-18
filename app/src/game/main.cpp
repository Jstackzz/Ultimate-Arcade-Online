// UltimateArcadeGame.exe: the games' own program. UltimateArcade.exe (the launcher: the menus and the online client)
// starts it when a game is wanted (GameHost.h) and talks to it over a local socket (GameLink.h); it plays every game in
// a window of its own (GameMain.qml), apart from the launcher's, so a stream can capture the game alone. It reads its
// own controllers and keys (InputHub: the controllers are its own while its window is the one in front, and all
// through an online match), runs the core, rollback and the game's screens, and ends when the launcher says so or goes.
//
//   UltimateArcadeGame.exe --host <pipe> --launcher-pid <pid> [--headless] [autoplay=attack|idle] [hashlog=<file>]
//                [--windowed WxH] [--roms <folder>] [--vpad] [--latency-test set=umk3 presses=10 out=<csv>
//                [runahead=0-3]]
//                                      as the launcher starts it (the rest for its tests: --online-test's copies play
//                                      without a window, --shot's windows have a fixed size, --vpad has a virtual
//                                      controller in place of the PC's, --latency-test measures a press's way to
//                                      the screen, LatencyProbe.h)
//   UltimateArcadeGame.exe --net-test ... | --training-test ... | --runahead-test ...   as UltimateArcade.exe's
//                                      (main.cpp there)
// Started by itself (a double-click), it starts the launcher instead.
#include "../CrashNote.h"
#include "../GameSession.h"
#include "../GameView.h"
#include "../InputHub.h"
#include "../LatencyProbe.h"
#include "../Library.h"
#include "../Settings.h"
#include "../TestModes.h"
#include "../TestPad.h"
#include "../Training.h"
#include "GameLink.h"

#include <QDir>
#include <QFile>
#include <QFont>
#include <QGuiApplication>
#include <QIcon>
#include <QMap>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>

#include <cstdio>
#include <memory>

#include <windows.h>

int main(int argc, char* argv[])
{
    crashnote::install("game");  // first: a crash from here on leaves a note for the launcher (CrashNote.h)
    // the least input delay: the window's swap chain holds one frame, not Qt's default two, so a frame drawn goes to
    // the next refresh (D3D11's frame latency; the game draws one small picture a frame, so nothing is lost by it)
    if (!qEnvironmentVariableIsSet("QT_D3D_MAX_FRAME_LATENCY"))
        qputenv("QT_D3D_MAX_FRAME_LATENCY", "1");
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Ultimate Arcade Online"));  // the launcher's data folder
    app.setOrganizationName(QString());
    app.setQuitOnLastWindowClosed(false);  // its window comes and goes; the launcher ends it

    const QStringList args = app.arguments();
    if (args.contains(QStringLiteral("--net-test")))
        return NetTest(app, args);
    if (args.contains(QStringLiteral("--training-test")))
        return TrainingTest(app, args);
    if (args.contains(QStringLiteral("--runahead-test")))
        return RunAheadTest(app, args);
    auto value = [&](const char* name) {
        const int i = args.indexOf(QLatin1String(name));
        return i >= 0 && i + 1 < args.size() ? args.at(i + 1) : QString();
    };
    QMap<QString, QString> kv;
    for (const QString& a : args)
        if (a.contains('=') && !a.startsWith(QLatin1String("--")))
            kv[a.section('=', 0, 0)] = a.section('=', 1);

    const QString host = value("--host");
    if (host.isEmpty()) {
        // a player started this one: the launcher is the way in
        const QString launcher = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("UltimateArcade.exe"));
        if (!QProcess::startDetached(launcher, {}))
            MessageBoxW(nullptr, L"Start Ultimate Arcade Online with UltimateArcade.exe: the games open from it.",
                        L"Ultimate Arcade Online", MB_OK | MB_ICONINFORMATION);
        return 0;
    }
    const bool headless = args.contains(QStringLiteral("--headless"));

    QFont font(QStringLiteral("Bahnschrift"));
    font.setPixelSize(18);
    app.setFont(font);

    // --latency-test: the probe first (its virtual controller is the only one SDL sees)
    std::unique_ptr<LatencyProbe> probe;
    if (args.contains(QStringLiteral("--latency-test"))) {
        LatencyProbe::Options o;
        o.set = kv.value("set", "umk3");
        o.out = kv.value("out");
        o.presses = kv.value("presses", "10").toInt();
        probe.reset(LatencyProbe::create(o));
    }
    const bool vpad = args.contains(QStringLiteral("--vpad"));
    if (vpad)
        TestPad::disableRealPads();

    Settings::readCopy();  // the launcher owns settings.ini: this process reads a copy, and sends its changes there
    Settings settings;
    crashnote::setDataDir(settings.dataDir());
    if (!value("--roms").isEmpty())
        settings.overrideRomDir(value("--roms"));
    const QStringList windowed = value("--windowed").split('x');
    if (windowed.size() == 2) {
        settings.overrideFullscreen(false);
        settings.overrideGameSize(QSize(windowed[0].toInt(), windowed[1].toInt()));
    }
    std::unique_ptr<InputHub> input;
    if (!headless)
        input = std::make_unique<InputHub>();
    TestPad pad;
    if (vpad)
        pad.attach();
    Training training(&settings);
    GameSession session(input.get());
    // run-ahead in local play (Settings, DISPLAY), as the settings say and whenever they change (--latency-test's
    // runahead= holds it for that run)
    const int runAheadHeld = kv.value("runahead", "-1").toInt();
    auto applyRunAhead = [&] {
        session.setRunAhead(qBound(0, runAheadHeld >= 0 ? runAheadHeld : settings.runAhead(), Settings::kMaxRunAhead));
    };
    applyRunAhead();
    QObject::connect(&settings, &Settings::changed, &session, applyRunAhead);
    Library library(&settings);
    if (kv.contains("autoplay"))
        session.setAutoplay(kv.value("autoplay"));
    else if (qEnvironmentVariableIsSet("MKA_AUTOPLAY"))  // tests: a --shot run's online matches play by themselves
        session.setAutoplay(qEnvironmentVariable("MKA_AUTOPLAY"));
    if (kv.contains("hashlog"))
        session.setHashLog(kv.value("hashlog"));
    else if (qEnvironmentVariableIsSet("MKA_HASHLOG"))  // tests: and their states' hashes, to compare with the other side
        session.setHashLog(qEnvironmentVariable("MKA_HASHLOG"));
    if (probe) {
        settings.setVolume(0);
        probe->attachPad();  // its virtual controller, pressed by its script
    }

    GameLink link(&session, &settings, input.get(), value("--launcher-pid").toLongLong());
    if (vpad)
        link.setTestPad(&pad);
    QObject::connect(&link, &GameLink::quitRequested, &app, [&] {
        session.stop();
        QCoreApplication::quit();
    });

    std::unique_ptr<QQmlApplicationEngine> engine;
    if (!headless) {
        qmlRegisterType<GameView>("MKArcade.Native", 1, 0, "GameView");
        qmlRegisterUncreatableType<GameSession>("MKArcade.Native", 1, 0, "GameSession", "use the session object");
        engine = std::make_unique<QQmlApplicationEngine>();
        QQmlContext* c = engine->rootContext();
        c->setContextProperty("appSettings", &settings);
        c->setContextProperty("input", input.get());
        c->setContextProperty("emu", &session);
        c->setContextProperty("training", &training);
        c->setContextProperty("library", &library);
        c->setContextProperty("online", link.online());
        c->setContextProperty("gameLink", &link);
        QObject::connect(engine.get(), &QQmlApplicationEngine::objectCreationFailed, &app,
                         [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
        engine->loadFromModule("MKArcadeGame", "GameMain");
        if (engine->rootObjects().isEmpty())
            return 1;
        auto* window = qobject_cast<QQuickWindow*>(engine->rootObjects().first());
        link.setWindow(window);
        // the game's picture as the window's icon (its card's, once the launcher kept one)
        QObject::connect(window, &QWindow::windowTitleChanged, window, [window, &settings] {
            const QString art = settings.artDir() + "/" + window->property("set").toString() + ".png";
            window->setIcon(QFile::exists(art) ? QIcon(art) : QIcon());
        });
        if (probe) {
            // the probe watches the game's window once it is up: on top, played as the active one, focus or not
            QObject::connect(window, &QWindow::visibleChanged, window, [window, &probe, &link](bool shown) {
                static bool started = false;
                if (!shown || started)
                    return;
                started = true;
                window->setProperty("testActive", true);
                const HWND hwnd = reinterpret_cast<HWND>(window->winId());
                SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                probe->finished = [hwnd, &link](int rc) {
                    SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                    link.send({{QStringLiteral("t"), QStringLiteral("testDone")}, {QStringLiteral("rc"), rc}});
                };
                QTimer::singleShot(1500, window, [window, &probe] {
                    auto* view = window->findChild<QQuickItem*>(QStringLiteral("gameView"));
                    if (!view) {
                        fprintf(stdout, "latency: no game view\n");
                        fflush(stdout);
                        return;
                    }
                    probe->watch(window, view);
                    probe->start();
                });
            });
        }
    }
    if (!link.connectTo(host))
        return 2;
    crashnote::armMainCrash();  // tests: MKA_TEST_CRASH=game-main
    const int rc = app.exec();
    session.stop();
    return rc;
}
