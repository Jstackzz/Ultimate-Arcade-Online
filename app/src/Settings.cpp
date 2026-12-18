#include "Settings.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QScreen>
#include <QStandardPaths>
#include <QWindow>

static Settings* g_instance = nullptr;

static void CopyTree(const QString& from, const QString& to)
{
    QDir().mkpath(to);
    const QFileInfoList entries =
        QDir(from).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden);
    for (const QFileInfo& fi : entries) {
        if (fi.isSymLink())
            continue;
        const QString dst = to + "/" + fi.fileName();
        if (fi.isDir())
            CopyTree(fi.absoluteFilePath(), dst);
        else
            QFile::copy(fi.absoluteFilePath(), dst);
    }
}

static QString DataDir()
{
    // tests: MKA_DATA_DIR gives a copy its own settings, account and sessions (two copies on one PC)
    QString d = qEnvironmentVariable("MKA_DATA_DIR");
    if (d.isEmpty())
        d = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    // Up to 0.1.2 the app was MK Arcade Online, its folder beside this one: the first start under the new name copies
    // what matters from it (the settings and sign-in, the games' battery RAM, the cards' pictures), so nobody signs in
    // again or loses a game's settings. The old folder stays as it was; its logs and match sessions stay there.
    const QString old = QFileInfo(d).absolutePath() + "/MK Arcade Online";
    if (!QDir(d).exists() && QDir(old).exists()) {
        QDir().mkpath(d);
        for (const char* name : {"nvram", "art", "support"})
            if (QDir(old + "/" + name).exists())
                CopyTree(old + "/" + name, d + "/" + name);
        QFile::copy(old + "/settings.ini", d + "/settings.ini");
    }
    QDir().mkpath(d);
    return d;
}

static bool g_readCopy = false;

// settings.ini, or the game's process's copy of it (Settings::readCopy), taken fresh
static QString SettingsFile()
{
    const QString real = DataDir() + "/settings.ini";
    if (!g_readCopy)
        return real;
    const QString copy = DataDir() + "/game-settings.ini";
    QFile::remove(copy);
    QFile::copy(real, copy);
    QFile(copy).setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    return copy;
}

void Settings::readCopy() { g_readCopy = true; }

Settings::Settings(QObject* parent)
    : QObject(parent), dataDir_(DataDir()), s_(SettingsFile(), QSettings::IniFormat)
{
    g_instance = this;
    QDir().mkpath(nvramDir());
    QDir().mkpath(supportDir());
    QDir().mkpath(artDir());
}

Settings* Settings::instance() { return g_instance; }

void Settings::put(const QString& key, const QVariant& v)
{
    if (s_.value(key) == v)
        return;
    s_.setValue(key, v);
    s_.sync();
    forward(key, v);
    emit changed();
}

void Settings::forward(const QString& key, const QVariant& v)
{
    if (!writer_)
        return;
    pending_.insert(key, v);
    writer_(key, v);
}

void Settings::reload()
{
    if (!g_readCopy)
        return;
    // the launcher's file again, over the copy; the game's own changes it has not written yet stay as they are
    const QString copy = s_.fileName();
    s_.sync();
    QFile::remove(copy);
    QFile::copy(DataDir() + "/settings.ini", copy);
    QFile(copy).setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    s_.sync();
    for (auto it = pending_.begin(); it != pending_.end();) {
        if (s_.value(it.key()) == it.value()) {
            it = pending_.erase(it);
        } else {
            s_.setValue(it.key(), it.value());
            ++it;
        }
    }
    s_.sync();
    emit changed();
}

void Settings::writeFromGame(const QString& key, const QVariant& value)
{
    // the game's window place is kept as keepGameWindow keeps it (without changed()); the rest as the menus change them
    if (key == QLatin1String("display/game_window")) {
        keepGameWindow(value.toRectF());
        return;
    }
    put(key, value);
}

QString Settings::romDir() const
{
    if (!romOverride_.isEmpty())
        return romOverride_;
    QString d = s_.value("library/rom_dir").toString();
    if (!d.isEmpty())
        return d;
    // first run: a "roms" folder beside the app, else the folder this project's ROM sets were found in
    const QString beside = QCoreApplication::applicationDirPath() + "/roms";
    if (QDir(beside).exists())
        return beside;
    const QString desktop =
        QStandardPaths::writableLocation(QStandardPaths::DesktopLocation) + "/UMKL";
    if (QDir(desktop).exists())
        return desktop;
    return beside;
}

QRect Settings::windowPlace(int minWidth, int minHeight) const
{
    return placeFrom(QStringLiteral("display/window"), minWidth, minHeight, nullptr);
}

QRect Settings::gameWindowPlace(int minWidth, int minHeight, QObject* beside) const
{
    // tests (--shot --size): a fixed size, centred on the menus' screen
    if (windowedOverride_ && gameSizeOverride_.isValid()) {
        const QWindow* w = qobject_cast<QWindow*>(beside);
        const QScreen* screen = w && w->screen() ? w->screen() : QGuiApplication::primaryScreen();
        const QRect desk = screen ? screen->availableGeometry() : QRect(0, 0, 1280, 720);
        return QRect(QPoint(desk.x() + (desk.width() - gameSizeOverride_.width()) / 2,
                            desk.y() + (desk.height() - gameSizeOverride_.height()) / 2), gameSizeOverride_);
    }
    return placeFrom(QStringLiteral("display/game_window"), minWidth, minHeight, qobject_cast<QWindow*>(beside));
}

QRect Settings::placeFrom(const QString& key, int minWidth, int minHeight, const QWindow* beside) const
{
    // a window's place and size are its inside's; Windows puts the title bar above, about 31 pixels at any scale
    constexpr int kTitle = 31;
    const QSize least(minWidth, minHeight);
    QRect r = s_.value(key).toRect();
    if (r.isValid()) {
        for (const QScreen* screen : QGuiApplication::screens()) {
            const QRect desk = screen->availableGeometry();
            // still on this screen: enough of its title bar there to take hold of
            const QRect bar(r.x(), r.y() - kTitle / 2, r.width(), 1);
            if ((desk & bar).width() < qMin(r.width(), 100))
                continue;
            // the screen smaller now (another resolution): no bigger than it, centred on it
            const QSize fits = r.size().boundedTo(QSize(desk.width(), desk.height() - kTitle)).expandedTo(least);
            if (fits != r.size())
                r = QRect(desk.x() + (desk.width() - fits.width()) / 2,
                          desk.y() + kTitle + (desk.height() - kTitle - fits.height()) / 2, fits.width(), fits.height());
            return r;
        }
    }
    // the first run: about 3/4 of the main screen's desktop (the menus' screen, for the game's window), 16:9 as the
    // menus are drawn (960x540 on a 1366x768 laptop, 1376x774 on 1080p, 1856x1044 on 1440p); off every screen (a
    // monitor unplugged): the size it had. Centred on that screen either way
    const QScreen* main = beside && beside->screen() ? beside->screen() : QGuiApplication::primaryScreen();
    const QRect desk = main ? main->availableGeometry() : QRect(0, 0, 1280, 720);
    QSize size = r.size();
    if (!r.isValid()) {
        const int width = qMin(desk.width() * 3 / 4, desk.height() * 3 / 4 * 16 / 9);
        size = QSize(width, width * 9 / 16);
    }
    size = size.boundedTo(QSize(desk.width(), desk.height() - kTitle)).expandedTo(least);
    return QRect(desk.x() + (desk.width() - size.width()) / 2,
                 desk.y() + kTitle + (desk.height() - kTitle - size.height()) / 2, size.width(), size.height());
}

void Settings::keepWindow(const QRectF& normal, bool maximized)
{
    if (windowedOverride_)
        return;
    // not through put(): nothing shows these, and changed() would have every other setting read again
    bool wrote = false;
    const QRect r = normal.toRect();
    if (r.isValid() && s_.value("display/window").toRect() != r) {
        s_.setValue("display/window", r);
        wrote = true;
    }
    if (windowMaximized() != maximized) {
        s_.setValue("display/window_maximized", maximized);
        wrote = true;
    }
    if (wrote)
        s_.sync();
}

void Settings::keepGameWindow(const QRectF& normal)
{
    const QRect r = normal.toRect();
    if (windowedOverride_ || !r.isValid() || s_.value("display/game_window").toRect() == r)
        return;
    s_.setValue("display/game_window", r);
    s_.sync();
    forward(QStringLiteral("display/game_window"), r);
}

void Settings::plainWindowState(QObject* window) const
{
    // hidden, a full screen window's state going back restores its saved style and place without showing it
    auto* w = qobject_cast<QWindow*>(window);
    if (w && !w->isVisible() && w->windowStates() != Qt::WindowNoState)
        w->setWindowStates(Qt::WindowNoState);
}

QString Settings::playerName() const
{
    QString n = s_.value("online/name").toString();
    return n.isEmpty() ? QStringLiteral("PLAYER") : n;
}

QString Settings::coreDll() const
{
    return QCoreApplication::applicationDirPath() + "/arcade_fbneo.dll";
}
