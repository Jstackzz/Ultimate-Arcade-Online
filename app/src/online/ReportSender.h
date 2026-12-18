#pragma once
// What the launcher sends the server about trouble, once it is signed in (docs/PROTOCOL.md 1.13): crash notes (HANDOFF
// P13, CrashNote.h): crash.txt as a crash_report, answered by crash_ack, then renamed so it goes once. A crash of the
// game's program goes as soon as the launcher sees it; one of the launcher's own at the next sign-in.
#include <QJsonObject>
#include <QObject>

class ServerClient;
class Settings;

class ReportSender : public QObject {
    Q_OBJECT
public:
    ReportSender(ServerClient* server, Settings* settings, QObject* parent = nullptr);

    // the crash note waiting, if any, to the server (when signed in)
    void sendCrashNote();

signals:
    void notice(const QString& text);  // a toast

private:
    void onMessage(const QJsonObject& msg);

    ServerClient* server_;
    Settings* settings_;
    bool crashSent_ = false;  // a crash_report is out, its crash_ack not back yet
};
