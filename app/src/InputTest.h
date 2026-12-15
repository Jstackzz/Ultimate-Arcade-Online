#pragma once
// --input-test (main.cpp): InputHub under a script, with virtual controllers and no window (InputTest.cpp)
#include <QStringList>

class QGuiApplication;

int InputTest(QGuiApplication& app, const QStringList& args);
