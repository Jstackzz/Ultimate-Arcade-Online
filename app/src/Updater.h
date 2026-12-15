#pragma once
// Updates from GitHub, inside the app. Once at each start the app asks GitHub, quietly, for the project's releases
// (GET api.github.com/repos/Jstackzz/Ultimate-Arcade-Online/releases: every release is a pre-release, and /latest
// answers 404 then) and takes the newest by version that is not a draft and has the players' zip
// (Ultimate-Arcade-Online-<version>-windows.zip, or MK-Arcade-Online-<version>-windows.zip up to 0.1.2). When it is
// newer than this app, the menus offer it (UpdatePrompt.qml): its version and the first lines of its release notes,
// A to update now, B for later. Offline, GitHub's limit of 60 checks an hour reached, anything else wrong: nothing is
// said. A build folder (build\<config>\app) is not checked: it updates with git.
//
// Updating: the zip downloads to a folder in %TEMP%, its size (and its SHA-256, when GitHub lists one) must be the
// release's, Windows' tar unpacks it (PowerShell's Expand-Archive if tar cannot), and a small script beside it waits
// for this app to close, copies the zip's top folder over the app's folder and starts the new version; the app closes
// itself. Only the files in the zip change: the roms folder and anything else of the player's stay, and the settings
// and the sign-in are in %APPDATA%. The script's log is update.log in the app's data folder.
//
// Tests, which touch nothing real:
//   --update-test <url>    the release list comes from there instead (a JSON file; plain http to this PC is allowed)
//   --update-dir <folder>  that folder is updated, and its program started, instead of the app's own
//   --update-selftest      checks the version order, the choice of release and the notes' summary, prints the results
//                          and exits (0: all passed)
#include <QCryptographicHash>
#include <QFile>
#include <QJsonObject>
#include <QObject>
#include <QPointer>

class QNetworkAccessManager;
class QNetworkReply;
class QProcess;

class Updater : public QObject {
    Q_OBJECT
    // idle (nothing to offer), checking, available (a newer release: the prompt offers it), downloading, unpacking,
    // ready (unpacked: it goes in once the prompt is up, not in the middle of a game), restarting (the script waits for
    // the app to close), failed (the prompt says why; A tries again)
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(bool prompt READ prompt NOTIFY changed)        // the menus show UpdatePrompt
    Q_PROPERTY(QString version READ version NOTIFY changed)   // the newer release's
    Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
    Q_PROPERTY(QString notes READ notes NOTIFY changed)       // its release notes' first lines: plain, headings in capitals
    Q_PROPERTY(double received READ received NOTIFY progressChanged)  // bytes of the zip downloaded so far
    Q_PROPERTY(double total READ total NOTIFY changed)                // the zip's size
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // the last check's outcome in a line, for a Settings row ("Checking for updates...", "0.2.0 is the newest version.")
    Q_PROPERTY(QString message READ message NOTIFY changed)

public:
    explicit Updater(QObject* parent = nullptr);  // the start's check follows by itself
    ~Updater() override;

    QString state() const;
    bool prompt() const { return prompt_; }
    QString version() const;
    QString currentVersion() const;
    QString notes() const { return notes_; }
    double received() const { return double(received_); }
    double total() const;
    QString error() const { return error_; }
    QString message() const { return message_; }

    // a check the player asks for (Settings) says what it found in a toast and offers a newer release again after a
    // "later"; a quiet one (the start's) says nothing unless there is a newer release
    Q_INVOKABLE void check(bool quiet = false);
    Q_INVOKABLE void update();   // A: download, check and unpack it (again, after a failure)
    Q_INVOKABLE void later();    // B: no prompt until the next check; a download or unpacking under way stops
    Q_INVOKABLE void install();  // ready: the script starts and the app closes

    // versions: an optional "v", numbers with dots (missing ones are 0: 0.2 == 0.2.0), an optional -pre-release (before
    // its release) and +build (no say in the order). compareVersions: 1 if a is newer than b, -1 if older, 0 if the
    // same; an invalid version is older than any valid one
    static bool validVersion(const QString& v);
    static int compareVersions(const QString& a, const QString& b);
    // from GitHub's list of releases (JSON): the newest usable one newer than `than`, as {version, notes, url, size,
    // sha256, name, page}; {} if none
    static QJsonObject pick(const QByteArray& json, const QString& than);
    // a release's notes as a few plain lines, from its "New in ..." heading when it has one
    static QString summary(const QString& body, int lines = 6);
    static int selfTest();  // --update-selftest

signals:
    void changed();
    void progressChanged();
    void notice(const QString& text);  // a toast

private:
    enum class Phase { Idle, Checking, Available, Downloading, Unpacking, Ready, Restarting, Failed };
    void checkAtStart();
    void setPhase(Phase phase);
    void onListed();
    void onData();
    void onDownloaded();
    void unpack(bool powershell);
    void onUnpacked(bool powershell, int exitCode);
    void fail(const QString& text);
    void stopWork();  // a download or unpacking under way stops, and the update's files in %TEMP% go
    void cleanUp();   // what an earlier update left in %TEMP%
    QString targetDir() const;  // the folder updated: the app's own, or --update-dir's

    QNetworkAccessManager* net_ = nullptr;
    QPointer<QNetworkReply> list_, download_;
    QPointer<QProcess> unzip_;
    QFile file_;
    QCryptographicHash hash_{QCryptographicHash::Sha256};
    qint64 received_ = 0;
    bool writeFailed_ = false;
    QJsonObject release_;  // pick()'s answer
    Phase phase_ = Phase::Idle;
    bool prompt_ = false;
    bool quiet_ = true;
    QString notes_, error_, message_;
    QString root_, exe_;           // the unpacked release's top folder, and its program's file name
    QString testList_, testDir_;   // --update-test, --update-dir
    void* lock_ = nullptr;         // install: held open until this process ends, which the script waits for
};
