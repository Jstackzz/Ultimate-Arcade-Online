#include "TestModes.h"

#include "GameSession.h"
#include "Settings.h"
#include "Training.h"

#include <QGuiApplication>
#include <QMap>
#include <QStringList>

#include <cstdio>

int NetTest(QGuiApplication& app, const QStringList& args)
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

int TrainingTest(QGuiApplication& app, const QStringList& args)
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
