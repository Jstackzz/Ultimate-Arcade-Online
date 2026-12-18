#include "GameProcess.h"

#include "../GameHost.h"
#include "AppPaths.h"

#include <QDateTime>
#include <QDir>
#include <QTimer>

namespace {
// the newest sessions' folders stay (a desync or crash report reads their game.log); older ones go
void PruneSessions(const QString& dir, int keep)
{
    QDir d(dir);
    const QFileInfoList all = d.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
    for (int i = keep; i < all.size(); i++)
        QDir(all[i].absoluteFilePath()).removeRecursively();
}
}  // namespace

GameProcess::GameProcess(const QString& gameId, int instance, QObject* parent)
    : QObject(parent), gameId_(gameId), instance_(instance)
{
}

GameProcess::~GameProcess()
{
    if (handle_ && GameHost::instance())
        GameHost::instance()->dropHandle(handle_);
}

qint64 GameProcess::pid() const { return running_ && GameHost::instance() ? GameHost::instance()->pid() : 0; }

bool GameProcess::start(const QString&, QString* error, bool)
{
    GameHost* host = GameHost::instance();
    if (!host) {
        if (error)
            *error = tr("The game is not available.");
        return false;
    }
    const QString base = paths::sessionsDir();
    PruneSessions(base, 20);
    sessionDir_ = QDir(base).filePath(QStringLiteral("%1-%2-%3")
                                          .arg(gameId_, QDateTime::currentDateTime().toString("yyyyMMdd-hhmmss"))
                                          .arg(instance_));
    QDir().mkpath(sessionDir_);
    exitCode_ = 0;
    running_ = true;
    setStatus(QStringLiteral("booting"));  // the LinkHandle says "ready" once the game's process has it
    handle_ = host->openHandle(this, gameId_, sessionDir_, error);
    if (!handle_) {
        running_ = false;
        return false;
    }
    return true;
}

void GameProcess::quit()
{
    if (!running_)
        return;
    if (handle_ && GameHost::instance())
        GameHost::instance()->dropHandle(handle_);
    handle_ = 0;
    running_ = false;
    exitLater(0, false);
}

void GameProcess::exitLater(int code, bool crashed)
{
    exitCode_ = code;
    QTimer::singleShot(0, this, [this, code, crashed] { emit exited(code, crashed); });
}

QHash<QString, QString> GameProcess::parseKeys(const QString& line)
{
    QHash<QString, QString> keys;
    const QStringList tokens = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (int i = 1; i < tokens.size(); i++) {
        const int eq = tokens[i].indexOf(QLatin1Char('='));
        if (eq > 0)
            keys.insert(tokens[i].left(eq), tokens[i].mid(eq + 1));
    }
    return keys;
}

void GameProcess::command(const QString& line)
{
    if (!running_ || !handle_ || !GameHost::instance())
        return;
    applog::write(QStringLiteral("game %1: %2").arg(gameId_, line));
    GameHost::instance()->command(handle_, line);
}

void GameProcess::onStatus(const QString& line)
{
    if (!running_)
        return;
    setStatus(line);
}

void GameProcess::onGone()
{
    // its player left the match (the pause menu): to the launcher, the game closed
    if (!running_)
        return;
    handle_ = 0;
    running_ = false;
    exitLater(0, false);
}

void GameProcess::onProcessEnded(int exitCode, bool crashed)
{
    if (!running_)
        return;
    handle_ = 0;
    setStatus(QStringLiteral("error exited"));
    running_ = false;
    exitLater(exitCode, crashed);
}

void GameProcess::setStatus(const QString& line)
{
    QTimer::singleShot(0, this, [this, line] {
        // a park while already at the hold point says "ready" again: MatchController waits for it to finish a match
        if (line == status_ && line != QLatin1String("ready"))
            return;
        status_ = line;
        emit statusChanged(line);
    });
}
