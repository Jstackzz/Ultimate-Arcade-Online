#include "ReportSender.h"

#include "../CrashNote.h"
#include "../Settings.h"
#include "AppPaths.h"
#include "ServerClient.h"

ReportSender::ReportSender(ServerClient* server, Settings* settings, QObject* parent)
    : QObject(parent), server_(server), settings_(settings)
{
    connect(server_, &ServerClient::message, this, &ReportSender::onMessage);
    connect(server_, &ServerClient::stateChanged, this, [this](ServerClient::State s) {
        if (s != ServerClient::State::LoggedIn)
            crashSent_ = false;  // no crash_ack on this connection: the note goes again at the next sign-in
    });
}

void ReportSender::sendCrashNote()
{
    crashnote::Note note;
    if (crashSent_ || !server_->isLoggedIn() || !crashnote::waiting(&note))
        return;
    crashSent_ = true;
    applog::write(QStringLiteral("crash note: sending %1 %2 at %3 during %4").arg(note.game, note.code, note.where,
                                                                                  note.during));
    server_->send({{QStringLiteral("type"), QStringLiteral("crash_report")},
                   {QStringLiteral("game"), note.game},
                   {QStringLiteral("code"), note.code},
                   {QStringLiteral("where"), note.where},
                   {QStringLiteral("during"), note.during}});
}

void ReportSender::onMessage(const QJsonObject& msg)
{
    const QString type = msg.value(QStringLiteral("type")).toString();
    const QString re = msg.value(QStringLiteral("re")).toString();
    if (type == QLatin1String("crash_ack") || (type == QLatin1String("error") && re == QLatin1String("crash_report"))) {
        // taken, or refused (refused again it would be at every sign-in): either way it has gone
        applog::write(type == QLatin1String("crash_ack")
                          ? QStringLiteral("crash note: the server has it")
                          : QStringLiteral("crash note: the server refused it: ") +
                                msg.value(QStringLiteral("message")).toString());
        crashnote::markSent();
        crashSent_ = false;
    }
}
