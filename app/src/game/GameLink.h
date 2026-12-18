#pragma once
// UltimateArcadeGame.exe's side of the pipe to the launcher (GamePipe.h, docs/GAME-PROCESS.md): what to play (a local
// game, Direct Connect, the online matches' start, park and quit lines through a LinkHandle each), the launcher's
// online state for the game's screens (OnlineMirror, the QML's `online`), the settings it changed; back go the game
// window's state, the matches' status lines and what the player chose on the game's screens. The process ends when
// the launcher says so or goes.
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QQuickWindow>
#include <QString>
#include <QVariantMap>

#include <functional>

class GamePipe;
class GameSession;
class InputHub;
class LinkHandle;
class Settings;
class TestPad;

// The launcher's OnlineHub as the game's screens see it: the search, a match found, a lobby's rating. What the player
// chooses there goes to the launcher, whose hub does it
class OnlineMirror : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString phase READ phase NOTIFY changed)
    Q_PROPERTY(QString phaseText READ phaseText NOTIFY changed)
    Q_PROPERTY(QString searchGame READ searchGame NOTIFY changed)
    Q_PROPERTY(bool searchRanked READ searchRanked NOTIFY changed)
    Q_PROPERTY(int searchSeconds READ searchSeconds NOTIFY changed)
    Q_PROPERTY(QVariantMap found READ found NOTIFY changed)
    Q_PROPERTY(int acceptSeconds READ acceptSeconds NOTIFY changed)
    Q_PROPERTY(bool autoAccepted READ autoAccepted NOTIFY changed)
    Q_PROPERTY(QString matchStage READ matchStage NOTIFY changed)
    Q_PROPERTY(QString account READ account NOTIFY changed)
    Q_PROPERTY(QVariantMap invitation READ invitation NOTIFY changed)
    Q_PROPERTY(int inviteSeconds READ inviteSeconds NOTIFY changed)
    Q_PROPERTY(QVariantMap series READ series NOTIFY changed)
    Q_PROPERTY(int seriesSeconds READ seriesSeconds NOTIFY changed)
    Q_PROPERTY(QVariantMap result READ result NOTIFY changed)
    Q_PROPERTY(bool willSearchOn READ willSearchOn NOTIFY changed)
    Q_PROPERTY(QVariantMap lobby READ lobby NOTIFY changed)
    Q_PROPERTY(bool canRate READ canRate NOTIFY changed)
    Q_PROPERTY(int rateSeconds READ rateSeconds NOTIFY changed)

public:
    explicit OnlineMirror(QObject* parent = nullptr) : QObject(parent) {}
    void setState(const QJsonObject& s);
    void setCall(std::function<void(const QString& name, const QJsonValue& arg)> call) { call_ = std::move(call); }

    QString phase() const { return s_.value(QStringLiteral("phase")).toString(); }
    QString phaseText() const { return s_.value(QStringLiteral("phaseText")).toString(); }
    QString searchGame() const { return s_.value(QStringLiteral("searchGame")).toString(); }
    bool searchRanked() const { return s_.value(QStringLiteral("searchRanked")).toBool(); }
    int searchSeconds() const { return s_.value(QStringLiteral("searchSeconds")).toInt(); }
    QVariantMap found() const { return s_.value(QStringLiteral("found")).toObject().toVariantMap(); }
    int acceptSeconds() const { return s_.value(QStringLiteral("acceptSeconds")).toInt(); }
    bool autoAccepted() const { return s_.value(QStringLiteral("autoAccepted")).toBool(); }
    QString matchStage() const { return s_.value(QStringLiteral("matchStage")).toString(); }
    QString account() const { return s_.value(QStringLiteral("account")).toString(); }
    QVariantMap invitation() const { return s_.value(QStringLiteral("invitation")).toObject().toVariantMap(); }
    int inviteSeconds() const { return s_.value(QStringLiteral("inviteSeconds")).toInt(); }
    QVariantMap series() const { return s_.value(QStringLiteral("series")).toObject().toVariantMap(); }
    int seriesSeconds() const { return s_.value(QStringLiteral("seriesSeconds")).toInt(); }
    QVariantMap result() const { return s_.value(QStringLiteral("result")).toObject().toVariantMap(); }
    bool willSearchOn() const { return s_.value(QStringLiteral("willSearchOn")).toBool(); }
    QVariantMap lobby() const { return s_.value(QStringLiteral("lobby")).toObject().toVariantMap(); }
    bool canRate() const { return s_.value(QStringLiteral("canRate")).toBool(); }
    int rateSeconds() const { return s_.value(QStringLiteral("rateSeconds")).toInt(); }

    Q_INVOKABLE void accept() { call(QStringLiteral("accept")); }
    Q_INVOKABLE void decline() { call(QStringLiteral("decline")); }
    Q_INVOKABLE void declineAndSearchOn() { call(QStringLiteral("declineAndSearchOn")); }
    Q_INVOKABLE void cancelSearch() { call(QStringLiteral("cancelSearch")); }
    Q_INVOKABLE void standDown() { call(QStringLiteral("standDown")); }
    Q_INVOKABLE void stopWatching() { call(QStringLiteral("stopWatching")); }
    Q_INVOKABLE void leaveLobby() { call(QStringLiteral("leaveLobby")); }
    Q_INVOKABLE void rate(int score) { call(QStringLiteral("rate"), score); }
    Q_INVOKABLE void rematch() { call(QStringLiteral("rematch")); }
    Q_INVOKABLE void answerInvite(bool accept) { call(QStringLiteral("answerInvite"), accept); }
    // a series left: the search it came from goes on (LEAVE), or not (BACK)
    Q_INVOKABLE void leaveSeries(bool searchOn = true) { call(QStringLiteral("leaveSeries"), searchOn); }
    Q_INVOKABLE void clearResult() { call(QStringLiteral("clearResult")); }

signals:
    void changed();
    void notice(const QString& text);

private:
    void call(const QString& name, const QJsonValue& arg = QJsonValue()) { if (call_) call_(name, arg); }
    QJsonObject s_;
    std::function<void(const QString&, const QJsonValue&)> call_;
};

class GameLink : public QObject {
    Q_OBJECT
public:
    GameLink(GameSession* session, Settings* settings, InputHub* input, qint64 launcherPid, QObject* parent = nullptr);
    ~GameLink() override;

    void setWindow(QQuickWindow* window) { window_ = window; }
    void setTestPad(TestPad* pad) { pad_ = pad; }
    OnlineMirror* online() { return &online_; }
    bool connectTo(const QString& serverName);
    void send(const QJsonObject& message);
    void sendLine(const QString& line);  // a test's output, printed by the launcher

    // GameMain.qml: the window's state, sent whenever it changes
    Q_INVOKABLE void windowState(bool open, const QString& set, const QString& mode, bool active);
    // the window is about to go: the launcher may take the foreground from this process
    Q_INVOKABLE void allowLauncher();
    // F3 (HANDOFF P14): what the window shows, the game's own picture and info.txt into a report's folder
    // (Report.h); the launcher adds its log and sends it to the server. Once in kGapMs at most
    Q_INVOKABLE void report();

signals:
    void quitRequested();

private:
    void onMessage(const QJsonObject& m);
    void openHandle(int h, const QString& gameId, const QString& dir);
    void runStep(const QString& step);  // tests: the --shot harness's steps for this window
    void shot(const QString& file, bool frame);
    void placeNear(const QJsonValue& launcher);  // [x, y, w, h]: the launcher's window

    GameSession* session_;
    Settings* settings_;
    InputHub* input_;
    qint64 launcherPid_;
    QPointer<QQuickWindow> window_;
    TestPad* pad_ = nullptr;
    GamePipe* pipe_ = nullptr;
    OnlineMirror online_;
    QHash<int, LinkHandle*> handles_;
    QJsonObject lastWindow_;
    qint64 lastReport_ = 0;
};
