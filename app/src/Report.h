#pragma once
// F3 reports (HANDOFF P14), the part both programs share. F3 in the game's window makes the game's program save what
// it shows into a folder of its own (final.jpg, the window; frame.png, the game's own picture; info.txt) and tell the
// launcher, whose ReportSender adds the end of its log and sends it all to the server in parts (docs/PROTOCOL.md
// 1.13.2). F3 in the launcher reports the launcher's window the same way.
#include <QByteArray>
#include <QImage>
#include <QString>
#include <QStringList>

class QQuickWindow;
class Settings;

namespace report {

// what may leave this PC: no IP address, no user folder (as MK3D's ReportSender and desync reports)
QByteArray clean(const QByteArray& raw);
// the end of a log (at most `bytes`), cleaned
QByteArray logTail(const QString& path, qint64 bytes = 256 << 10);
// a new folder for a report under <data>/reports, named by the time; the oldest go, so at most 3 stay
QString newFolder(const QString& dataDir);
// a picture as JPEG, at most maxWidth wide
QByteArray jpeg(QImage img, int maxWidth = 1920, int quality = 90);
// info.txt: the version, where F3 was pressed, the game and mode, the window and the display settings, then `more`
QString info(const QString& from, const QString& game, const QString& mode, const Settings* settings,
             QQuickWindow* window, const QStringList& more = {});
// one report at a time: a second F3 within this many ms of the first is let go (grabbing a window stalls it a moment)
constexpr qint64 kGapMs = 3000;

}  // namespace report
