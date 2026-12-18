#pragma once
// What the launcher sends the server about trouble, once it is signed in (docs/PROTOCOL.md 1.13):
// - crash notes (HANDOFF P13, CrashNote.h): crash.txt as a crash_report, answered by crash_ack, then renamed so it
//   goes once. A crash of the game's program goes as soon as the launcher sees it; one of the launcher's own at the
//   next sign-in.
// - F3 reports (HANDOFF P14, Report.h), as MK3D's ReportSender: a report's folder (the game's program made it, or this
//   one for its own window) plus the end of online.log and, for a server's match, of its game.log, all through
//   report::clean(); sent in parts of 11,400 bytes, two every 0.1 s so a match's own messages pass, then report_done,
//   answered by report_saved. A toast says it went, or why not.
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QQuickWindow>
#include <QTimer>

#include <functional>

class ServerClient;
class Settings;

class ReportSender : public QObject {
    Q_OBJECT
public:
    ReportSender(ServerClient* server, Settings* settings, QObject* parent = nullptr);

    // the launcher's window, for F3 there; extra: lines for its info.txt (the online state)
    void setWindow(QQuickWindow* window) { window_ = window; }
    void setInfo(std::function<QStringList()> extra) { extra_ = std::move(extra); }

    // the crash note waiting, if any, to the server (when signed in)
    void sendCrashNote();
    // F3 in the launcher's window: game is the card it shows
    Q_INVOKABLE void report(const QString& game);
    // the game's program made a report's folder (its "report" message)
    void fromGame(const QJsonObject& m);

signals:
    void notice(const QString& text);  // a toast

private:
    struct File {
        QString name;
        QByteArray data;
        bool zlib;
    };
    void send(const QString& game, const QString& mode, QList<File> files);
    void sendSome();
    void onMessage(const QJsonObject& msg);
    void finish(const QString& text, bool ok);

    ServerClient* server_;
    Settings* settings_;
    QPointer<QQuickWindow> window_;
    std::function<QStringList()> extra_;
    QTimer sendTimer_;
    QList<QJsonObject> outbox_;  // the report being sent: its parts, then report_done
    QString sending_;            // its id
    int files_ = 0;
    qint64 lastReport_ = 0;
    bool crashSent_ = false;     // a crash_report is out, its crash_ack not back yet
};
