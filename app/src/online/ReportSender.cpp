#include "ReportSender.h"

#include "../CrashNote.h"
#include "../Report.h"
#include "../Settings.h"
#include "AppPaths.h"
#include "ServerClient.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QQuickWindow>
#include <QRandomGenerator>
#include <QRegularExpression>

#include <algorithm>

namespace {

constexpr int kPartBytes = 11400;  // a report_file part's bytes (base64 under the server's 16000)
constexpr int kPartsPerTick = 2;   // every 100 ms: about 230 KB a second

QString GameId(const QString& set)
{
    static const QStringList games = {QStringLiteral("mk"), QStringLiteral("mk2"), QStringLiteral("mk3"),
                                      QStringLiteral("umk3")};
    return games.contains(set) ? set : QStringLiteral("umk3");  // the server takes only these four
}

}  // namespace

ReportSender::ReportSender(ServerClient* server, Settings* settings, QObject* parent)
    : QObject(parent), server_(server), settings_(settings)
{
    sendTimer_.setInterval(100);
    connect(&sendTimer_, &QTimer::timeout, this, &ReportSender::sendSome);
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

void ReportSender::report(const QString& game)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - lastReport_ < report::kGapMs)
        return;
    lastReport_ = now;
    QList<File> files;
    if (window_ && window_->isVisible())
        files.append({QStringLiteral("final.jpg"), report::jpeg(window_->grabWindow()), false});
    const QString info = report::info(QStringLiteral("the launcher's window"), game, QStringLiteral("menus"), settings_,
                                      window_, extra_ ? extra_() : QStringList());
    files.append({QStringLiteral("info.txt"), qCompress(info.toUtf8(), 9), true});
    send(game, QString(), std::move(files));
}

void ReportSender::fromGame(const QJsonObject& m)
{
    // only the game's report folders, and only the files it named
    const QString dir = QDir::cleanPath(m.value(QStringLiteral("dir")).toString());
    if (QDir::cleanPath(QFileInfo(dir).absolutePath()) != QDir::cleanPath(settings_->dataDir() + QStringLiteral("/reports")))
        return;
    static const QRegularExpression name(QStringLiteral("[A-Za-z0-9_-]{1,40}\\.(jpg|png|txt)"));
    QList<File> files;
    for (const QJsonValue& v : m.value(QStringLiteral("files")).toArray()) {
        const QString n = v.toString();
        QFile f(dir + QLatin1Char('/') + n);
        if (!name.match(n).hasMatch() || !f.open(QIODevice::ReadOnly))
            continue;
        const QByteArray data = f.read(8 << 20);
        if (n.endsWith(QLatin1String(".txt")))
            files.append({n, qCompress(report::clean(data), 9), true});
        else
            files.append({n, data, false});
    }
    send(m.value(QStringLiteral("set")).toString(), m.value(QStringLiteral("mode")).toString(), std::move(files));
}

void ReportSender::send(const QString& game, const QString& mode, QList<File> files)
{
    if (!sending_.isEmpty()) {
        emit notice(tr("Report not sent: the last one is still on its way."));
        return;
    }
    if (!server_->isLoggedIn()) {
        applog::write(QStringLiteral("F3 report: not sent, not signed in"));
        emit notice(tr("Report not sent: sign in to the server first."));
        return;
    }
    // the end of the launcher's log, and of a server match's game log (the newest session's)
    const QByteArray online = report::logTail(settings_->dataDir() + QStringLiteral("/online.log"));
    if (!online.isEmpty())
        files.append({QStringLiteral("online.log"), qCompress(online, 9), true});
    if (mode == QLatin1String("link")) {
        const QFileInfoList sessions = QDir(paths::sessionsDir()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot,
                                                                                QDir::Time);
        if (!sessions.isEmpty()) {
            const QByteArray log = report::logTail(sessions.first().filePath() + QStringLiteral("/game.log"));
            if (!log.isEmpty())
                files.append({QStringLiteral("game.log"), qCompress(log, 9), true});
        }
    }
    const QString gameId = GameId(game);
    sending_ = QStringLiteral("%1").arg(QRandomGenerator::global()->generate64(), 16, 16, QLatin1Char('0')).left(16);
    files_ = int(files.size());
    qint64 bytes = 0;
    for (const File& f : files) {
        bytes += f.data.size();
        const int parts = std::max(1, int((f.data.size() + kPartBytes - 1) / kPartBytes));
        for (int i = 0; i < parts; i++) {
            QJsonObject p{{QStringLiteral("type"), QStringLiteral("report_file")},
                          {QStringLiteral("report"), sending_},
                          {QStringLiteral("game"), gameId},
                          {QStringLiteral("name"), f.name},
                          {QStringLiteral("part"), i},
                          {QStringLiteral("parts"), parts},
                          {QStringLiteral("data"),
                           QString::fromLatin1(f.data.mid(qsizetype(i) * kPartBytes, kPartBytes).toBase64())}};
            if (f.zlib)
                p.insert(QStringLiteral("zlib"), true);
            outbox_.append(p);
        }
    }
    outbox_.append({{QStringLiteral("type"), QStringLiteral("report_done")}, {QStringLiteral("report"), sending_}});
    applog::write(QStringLiteral("F3 report %1 (%2): sending %3 files, %4 KB").arg(sending_, gameId).arg(files_).arg(bytes / 1024));
    sendTimer_.start();
}

void ReportSender::sendSome()
{
    if (outbox_.isEmpty()) {
        sendTimer_.stop();
        return;
    }
    if (!server_->isLoggedIn()) {  // the server drops a report with its connection
        finish(tr("Report not sent: the connection to the server dropped."), false);
        return;
    }
    for (int i = 0; i < kPartsPerTick && !outbox_.isEmpty(); i++)
        server_->send(outbox_.takeFirst());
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
        return;
    }
    if (sending_.isEmpty())
        return;
    if (type == QLatin1String("report_saved") && msg.value(QStringLiteral("report")).toString() == sending_)
        finish(tr("Report sent, thank you."), true);
    else if (type == QLatin1String("error") && (re == QLatin1String("report_file") || re == QLatin1String("report_done")))
        finish(tr("Report not sent: %1").arg(msg.value(QStringLiteral("message")).toString()), false);
}

void ReportSender::finish(const QString& text, bool ok)
{
    applog::write(QStringLiteral("F3 report %1: %2").arg(sending_, ok ? QStringLiteral("saved by the server") : text));
    outbox_.clear();
    sendTimer_.stop();
    sending_.clear();
    emit notice(text);
}
