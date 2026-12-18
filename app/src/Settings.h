#pragma once
// The player's settings (an INI file in %APPDATA%\Ultimate Arcade Online) and the folders the app keeps its data in.
#include "Controls.h"

#include <QHash>
#include <QObject>
#include <QRect>
#include <QSettings>
#include <QSize>
#include <QString>

#include <functional>

class QWindow;

class Settings : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString romDir READ romDir WRITE setRomDir NOTIFY changed)
    Q_PROPERTY(bool menusFullscreen READ menusFullscreen WRITE setMenusFullscreen NOTIFY changed)
    Q_PROPERTY(bool gamesFullscreen READ gamesFullscreen WRITE setGamesFullscreen NOTIFY changed)
    Q_PROPERTY(bool smooth READ smooth WRITE setSmooth NOTIFY changed)
    Q_PROPERTY(QString scaleMode READ scaleMode WRITE setScaleMode NOTIFY changed)  // fit, stretch, pixel
    Q_PROPERTY(int volume READ volume WRITE setVolume NOTIFY changed)
    Q_PROPERTY(int menuVolume READ menuVolume WRITE setMenuVolume NOTIFY changed)  // the attract mode behind menus
    Q_PROPERTY(int runAhead READ runAhead WRITE setRunAhead NOTIFY changed)
    Q_PROPERTY(QString playerName READ playerName WRITE setPlayerName NOTIFY changed)
    Q_PROPERTY(QString server READ server WRITE setServer NOTIFY changed)
    Q_PROPERTY(int inputDelay READ inputDelay WRITE setInputDelay NOTIFY changed)
    Q_PROPERTY(int netPort READ netPort WRITE setNetPort NOTIFY changed)
    Q_PROPERTY(QString lastPeer READ lastPeer WRITE setLastPeer NOTIFY changed)
    Q_PROPERTY(QString region READ region WRITE setRegion NOTIFY changed)
    Q_PROPERTY(int maxPing READ maxPing WRITE setMaxPing NOTIFY changed)
    Q_PROPERTY(bool searchAgain READ searchAgain WRITE setSearchAgain NOTIFY changed)
    Q_PROPERTY(bool autoAccept READ autoAccept WRITE setAutoAccept NOTIFY changed)
    Q_PROPERTY(bool foundSound READ foundSound WRITE setFoundSound NOTIFY changed)
    Q_PROPERTY(bool trainWhileSearching READ trainWhileSearching WRITE setTrainWhileSearching NOTIFY changed)
    Q_PROPERTY(bool hideIp READ hideIp WRITE setHideIp NOTIFY changed)
    Q_PROPERTY(bool hideIpAlways READ hideIpAlways WRITE setHideIpAlways NOTIFY changed)
    Q_PROPERTY(bool upnp READ upnp WRITE setUpnp NOTIFY changed)
    Q_PROPERTY(QString dataDir READ dataDir CONSTANT)

public:
    explicit Settings(QObject* parent = nullptr);
    static Settings* instance();

    QString romDir() const;
    void setRomDir(const QString& v) { put("library/rom_dir", v); }
    // tests: a ROM folder for this run only, the settings file untouched
    void overrideRomDir(const QString& v) { romOverride_ = v; }
    // the menus in a window (the default: a launcher, as MK3D's) or full screen, and the games full screen (the
    // default) or in that window. New keys: the old display/fullscreen, true for everyone, is not carried over
    bool menusFullscreen() const { return !windowedOverride_ && s_.value("display/menus_fullscreen", false).toBool(); }
    void setMenusFullscreen(bool v) { put("display/menus_fullscreen", v); }
    bool gamesFullscreen() const { return !windowedOverride_ && s_.value("display/games_fullscreen", true).toBool(); }
    void setGamesFullscreen(bool v) { put("display/games_fullscreen", v); }
    // tests (--shot): the menus and the games in a window, and the player's window place left as it is
    void overrideFullscreen(bool on) { windowedOverride_ = !on; }
    // the menus' window: where it opens (its place and size from last time while that is on a screen, else centred
    // on the main screen, at first about 3/4 of it), whether it was maximized, and keeping both for the next run
    // (its place and size as a plain window: an empty rect keeps the last one)
    Q_INVOKABLE QRect windowPlace(int minWidth, int minHeight) const;
    Q_INVOKABLE bool windowMaximized() const
    {
        return !windowedOverride_ && s_.value("display/window_maximized", false).toBool();
    }
    Q_INVOKABLE void keepWindow(const QRectF& normal, bool maximized);
    // the game's own window, when games are in a window: its place is kept apart from the menus' (display/game_window),
    // and it opens on the same screen as `beside`, the menus' window, when it has no place of its own yet
    Q_INVOKABLE QRect gameWindowPlace(int minWidth, int minHeight, QObject* beside) const;
    Q_INVOKABLE void keepGameWindow(const QRectF& normal);
    // a hidden window's state (full screen, maximized) back to a plain window's, without showing it. Qt keeps a
    // window's state while it is hidden: the game's window hidden full screen, then given its windowed place as it
    // opens again, came back at that place without a frame, Qt still calling it full screen, so asking for full screen
    // (its opening, F11) changed nothing (GameWindow.qml calls this before it sets the place)
    Q_INVOKABLE void plainWindowState(QObject* window) const;
    void overrideGameSize(const QSize& v) { gameSizeOverride_ = v; }  // tests (--shot --size)
    bool smooth() const { return s_.value("display/smooth", false).toBool(); }
    void setSmooth(bool v) { put("display/smooth", v); }
    QString scaleMode() const { return s_.value("display/scale", "fit").toString(); }
    void setScaleMode(const QString& v) { put("display/scale", v); }
    int volume() const { return s_.value("sound/volume", 80).toInt(); }
    void setVolume(int v) { put("sound/volume", qBound(0, v, 100)); }
    int menuVolume() const { return s_.value("sound/menu_volume", 35).toInt(); }
    void setMenuVolume(int v) { put("sound/menu_volume", qBound(0, v, 100)); }
    // run-ahead in local play (Arcade, Versus, Training), 0 (off) to kMaxRunAhead frames: the picture shows the game
    // that many frames on, so a press shows that much sooner (GameSession's RunAhead). Online play never runs ahead.
    // 2 by default: the games' own lag (--latency-test) is 2 frames for a step, a crouch and the select screens and 3
    // for an attack; past 2 the quicker ones lose their first frames (a picture skipped), for about 3 ms a frame
    static constexpr int kMaxRunAhead = 3;
    static constexpr int kDefaultRunAhead = 2;
    int runAhead() const { return qBound(0, s_.value("play/run_ahead", kDefaultRunAhead).toInt(), kMaxRunAhead); }
    void setRunAhead(int v) { put("play/run_ahead", qBound(0, v, kMaxRunAhead)); }
    // what a player's buttons and keys do in the games, [controls] (Controls.h). InputHub keeps them and says when
    // they change, so not through put() and changed()
    controls::Player playerControls(int player) const { return controls::Load(s_, player); }
    void setPlayerControls(int player, const controls::Player& p)
    {
        controls::Save(s_, player, p);
        s_.sync();
    }
    QString playerName() const;
    void setPlayerName(const QString& v) { put("online/name", v.left(16)); }
    QString savedName() const { return s_.value("online/name").toString(); }  // empty before a first sign-in
    // the MK3D server on Oracle Cloud, shared with MK3D (the server keeps the two products apart); its certificate
    // is pinned by fingerprint
    QString server() const
    {
        return !serverOverride_.isEmpty() ? serverOverride_
                                          : s_.value("online/server", "129.80.13.245:7777").toString();
    }
    void setServer(const QString& v) { put("online/server", v); }
    QString fingerprint() const
    {
        return !fingerprintOverride_.isEmpty()
                   ? fingerprintOverride_
                   : s_.value("online/fingerprint",
                              "C9:D3:E6:40:B9:8D:4E:1C:B6:5C:9A:2A:67:3F:D4:31:51:34:73:69:A2:CC:3E:0E:46:68:B9:93:69:00:D4:C1")
                         .toString();
    }
    // tests: another server (a local one) and game port for this run only, the settings file untouched
    void overrideServer(const QString& address, const QString& fingerprint)
    {
        serverOverride_ = address;
        fingerprintOverride_ = fingerprint;
    }
    void overrideNetPort(int port) { portOverride_ = port; }
    QString region() const { return s_.value("online/region", "na").toString(); }
    void setRegion(const QString& v) { put("online/region", v); }
    int maxPing() const { return s_.value("online/max_ping", 0).toInt(); }  // 0: any
    void setMaxPing(int v) { put("online/max_ping", qMax(0, v)); }
    bool searchAgain() const { return s_.value("online/search_again", true).toBool(); }
    void setSearchAgain(bool v) { put("online/search_again", v); }
    // a Ranked or Kasual match found is accepted at once (declining it takes B held for a second)
    bool autoAccept() const { return s_.value("online/auto_accept", false).toBool(); }  // off: A or a click accepts MATCH FOUND
    void setAutoAccept(bool v) { put("online/auto_accept", v); }
    // a chime when a match is found (FoundSound.h), on unless turned off; its level does not follow the games' volume
    bool foundSound() const { return s_.value("online/found_sound", true).toBool(); }
    void setFoundSound(bool v) { put("online/found_sound", v); }
    // a Ranked or Kasual search puts the player in that game's Training while it waits (SearchTraining.qml)
    bool trainWhileSearching() const { return s_.value("online/train_while_searching", true).toBool(); }
    void setTrainWhileSearching(bool v) { put("online/train_while_searching", v); }
    bool hideIp() const { return s_.value("online/hide_ip", false).toBool(); }
    void setHideIp(bool v) { put("online/hide_ip", v); }
    // hide_ip on, and never a direct try even when the ping through the server is high (the server's `hide_always`):
    // Settings' three choices are No, Yes (unless the ping gets too high) and Yes, always
    bool hideIpAlways() const { return s_.value("online/hide_ip_always", false).toBool(); }
    void setHideIpAlways(bool v) { put("online/hide_ip_always", v); }
    // open the game port on the router (UPnP), on unless turned off. A test never does it (upnpForcedOff, main.cpp):
    // it would open a port on a real router
    bool upnp() const { return s_.value("online/upnp", true).toBool(); }
    void setUpnp(bool v) { put("online/upnp", v); }
    bool upnpForcedOff() const { return upnpOff_; }
    void overrideUpnpOff(bool on) { upnpOff_ = on; }
    // "remember me": the server's login token (30 days from its last use), empty when none
    QString token() const { return s_.value("online/token", "").toString(); }
    void setToken(const QString& v) { put("online/token", v); }
    // tests: two copies on one PC reach each other over loopback only
    bool loopbackOnly() const { return loopback_; }
    void overrideLoopback(bool on) { loopback_ = on; }
    // 0 to 4 frames, the most the server takes (an older 5 or 6 reads as 4). 0 unless the player saved another: a
    // match takes the larger of both players' values and what its ping needs (MatchController autoDelayFor), so a near
    // opponent plays with none and a far one with the frames the ping asks for (docs/ROADMAP.md, Rollback netplay)
    int inputDelay() const { return qBound(0, s_.value("online/delay", 0).toInt(), 4); }
    void setInputDelay(int v) { put("online/delay", qBound(0, v, 4)); }
    int netPort() const { return portOverride_ > 0 ? portOverride_ : s_.value("online/port", 7101).toInt(); }
    void setNetPort(int v) { put("online/port", qBound(1024, v, 65535)); }
    QString lastPeer() const { return s_.value("online/last_peer", "").toString(); }
    void setLastPeer(const QString& v) { put("online/last_peer", v); }

    // options their owner keeps by key (Training's, in [training])
    QVariant value(const QString& key, const QVariant& fallback) const { return s_.value(key, fallback); }
    void setValue(const QString& key, const QVariant& v) { put(key, v); }

    QString dataDir() const { return dataDir_; }
    QString nvramDir() const { return dataDir_ + "/nvram"; }
    QString supportDir() const { return dataDir_ + "/support"; }
    QString artDir() const { return dataDir_ + "/art"; }
    QString coreDll() const;

    // The game's own process (UltimateArcadeGame.exe) never writes settings.ini: the launcher owns the file. Called
    // before its Settings is made, it reads a copy (game-settings.ini beside it); what the game changes (the
    // full-screen switch, its window's place, Training's options) goes into the copy and to writer, the launcher,
    // which writes the real file. reload(): the launcher changed the file, the copy is taken again (the game's own
    // changes still on their way stay)
    static void readCopy();
    void setWriter(std::function<void(const QString& key, const QVariant& value)> writer) { writer_ = std::move(writer); }
    void reload();
    // the launcher: a change from the game's process, written as the player's own
    void writeFromGame(const QString& key, const QVariant& value);

signals:
    void changed();

private:
    QRect placeFrom(const QString& key, int minWidth, int minHeight, const QWindow* beside) const;
    void put(const QString& key, const QVariant& v);
    void forward(const QString& key, const QVariant& v);
    std::function<void(const QString&, const QVariant&)> writer_;
    QHash<QString, QVariant> pending_;  // the game's: changes the launcher has not written yet
    QString dataDir_;
    QString romOverride_;
    bool windowedOverride_ = false;
    QSize gameSizeOverride_;
    bool loopback_ = false;
    bool upnpOff_ = false;
    QString serverOverride_, fingerprintOverride_;
    int portOverride_ = 0;
    mutable QSettings s_;
};
