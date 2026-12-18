#include "Report.h"

#include "Settings.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QScreen>

namespace report {

QByteArray clean(const QByteArray& raw)
{
    static const QRegularExpression ip(QStringLiteral("\\b\\d{1,3}(\\.\\d{1,3}){3}\\b"));
    // a user's folder, with either slash (Qt's own paths use /): C:\Users\<name>, C:/Users/<name>
    static const QRegularExpression home(QStringLiteral("([A-Za-z]:[\\\\/]Users[\\\\/])[^\\\\/\\r\\n]+"),
                                         QRegularExpression::CaseInsensitiveOption);
    QString text = QString::fromUtf8(raw);
    text.replace(ip, QStringLiteral("x.x.x.x"));
    text.replace(home, QStringLiteral("\\1*"));
    return text.toUtf8();
}

QByteArray logTail(const QString& path, qint64 bytes)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    if (f.size() > bytes) {
        f.seek(f.size() - bytes);
        f.readLine();  // from the first whole line
    }
    return clean(f.readAll());
}

QString newFolder(const QString& dataDir)
{
    QDir root(dataDir + QStringLiteral("/reports"));
    root.mkpath(QStringLiteral("."));
    QStringList old = root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    while (old.size() >= 3)
        QDir(root.filePath(old.takeFirst())).removeRecursively();
    QString name = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
    root.mkpath(name);
    return root.filePath(name);
}

QByteArray jpeg(QImage img, int maxWidth, int quality)
{
    if (img.width() > maxWidth)
        img = img.scaledToWidth(maxWidth, Qt::SmoothTransformation);
    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    img.convertToFormat(QImage::Format_RGB888).save(&buf, "JPG", quality);
    return out;
}

QString info(const QString& from, const QString& game, const QString& mode, const Settings* settings,
             QQuickWindow* window, const QStringList& more)
{
    static const char* const kinds[] = {"hidden", "automatic", "windowed", "minimized", "maximized", "full screen"};
    QStringList lines{QStringLiteral("Ultimate Arcade Online " MKA_VERSION),
                      QStringLiteral("from: ") + from,
                      QStringLiteral("game: %1, mode: %2").arg(game.isEmpty() ? QStringLiteral("none") : game,
                                                              mode.isEmpty() ? QStringLiteral("none") : mode),
                      QStringLiteral("time: ") +
                          QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss 'UTC'"))};
    if (window) {
        const QScreen* sc = window->screen();
        lines << QStringLiteral("window: %1, %2x%3 (device pixel ratio %4), screen %5x%6 at %7 Hz")
                     .arg(QLatin1String(window->isVisible() ? kinds[window->visibility()] : "closed"))
                     .arg(window->width())
                     .arg(window->height())
                     .arg(window->devicePixelRatio())
                     .arg(sc ? sc->size().width() : 0)
                     .arg(sc ? sc->size().height() : 0)
                     .arg(sc ? sc->refreshRate() : 0.0, 0, 'f', 1);
    }
    if (settings)
        lines << QStringLiteral("display: games %1, menus %2, scale %3, smooth %4, run-ahead %5")
                     .arg(settings->gamesFullscreen() ? QStringLiteral("full screen") : QStringLiteral("windowed"),
                          settings->menusFullscreen() ? QStringLiteral("full screen") : QStringLiteral("windowed"),
                          settings->scaleMode(), settings->smooth() ? QStringLiteral("on") : QStringLiteral("off"))
                     .arg(settings->runAhead())
              << QStringLiteral("online: input delay %1, hide my IP %2")
                     .arg(settings->inputDelay())
                     .arg(settings->hideIp() ? QStringLiteral("on") : QStringLiteral("off"));
    lines << more;
    return QString::fromUtf8(clean(lines.join('\n').toUtf8())) + '\n';
}

}  // namespace report
