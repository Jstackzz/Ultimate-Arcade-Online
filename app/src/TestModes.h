#pragma once
// The test modes both programs run (UltimateArcade.exe and UltimateArcadeGame.exe: the games' code is the same in
// each), without a window: --net-test, --training-test and --runahead-test (main.cpp describes them).
#include <QStringList>

class QGuiApplication;

int NetTest(QGuiApplication& app, const QStringList& args);
int TrainingTest(QGuiApplication& app, const QStringList& args);
int RunAheadTest(QGuiApplication& app, const QStringList& args);
