#include "Updater.h"

#include "GameHost.h"

#include "online/AppPaths.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>

#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cstdio>
#include <vector>

namespace {

const char kReleases[] = "https://api.github.com/repos/Jstackzz/Ultimate-Arcade-Online/releases";
// the players' zip, <prefix><version>-windows.zip: named after the app now, and as it was up to 0.1.2
const char* const kZipPrefixes[] = {"Ultimate-Arcade-Online-", "MK-Arcade-Online-"};
const char kZipSuffix[] = "-windows.zip";
const double kMaxZip = 2.0 * 1024 * 1024 * 1024;  // anything bigger is not the players' zip

// install.cmd. It waits for the app to close (the app holds UAO_LOCK open until it ends, and the file goes with it;
// after two minutes the app is ended), copies the release's files over the app's folder with robocopy (no /PURGE:
// nothing else there is touched), once more if a file was held, deletes the download and starts the app: with
// --updated <version before> if every file went in, --update-failed <version before> if not. Plain ASCII, the paths
// in UAO_* variables: no code page or quoting can garble them. Its log (UAO_LOG) is UTF-16, as robocopy can write
// it: the app starts the file with its byte order mark, cmd /u and robocopy /unilog+ add to it.
const char kScript[] = R"cmd(@echo off
rem Ultimate Arcade Online's update, written by the app (Updater.cpp): once the app has closed, the new version's
rem files go over the old ones (only the files in its zip: the roms and the player's own files stay), then the new
rem version starts. The paths come in UAO_* environment variables.
setlocal EnableExtensions DisableDelayedExpansion
set "self=%~f0"
>> "%UAO_LOG%" echo %date% %time% updating %UAO_OLD% to %UAO_NEW% in "%UAO_TO%" once the app has closed
set /a waited=0
:wait
if not exist "%UAO_LOCK%" goto closed
set /a waited+=1
if %waited% geq 120 goto stuck
ping -n 2 127.0.0.1 > nul
goto wait
:stuck
>> "%UAO_LOG%" echo %date% %time% the app did not close in 2 minutes: ending it
taskkill /f /pid %UAO_PID% > nul 2>&1
ping -n 3 127.0.0.1 > nul
:closed
>> "%UAO_LOG%" echo %date% %time% copying the new files
set "outcome=--updated"
robocopy "%UAO_FROM%" "%UAO_TO%" /e /is /it /r:10 /w:1 /np /ndl /unilog+:"%UAO_LOG%"
if not errorlevel 8 goto copied
>> "%UAO_LOG%" echo %date% %time% some files could not be replaced: once more in 5 seconds
ping -n 6 127.0.0.1 > nul
robocopy "%UAO_FROM%" "%UAO_TO%" /e /is /it /r:10 /w:1 /np /ndl /unilog+:"%UAO_LOG%"
if errorlevel 8 set "outcome=--update-failed"
:copied
>> "%UAO_LOG%" echo %date% %time% done (%outcome%): starting "%UAO_EXE%"
rmdir /s /q "%UAO_STAGE%" 2> nul
del /f /q "%UAO_ZIP%" 2> nul
start "" /d "%UAO_TO%" "%UAO_EXE%" %outcome% %UAO_OLD%
(goto) 2> nul & del "%self%"
)cmd";

QString appVersion() { return QStringLiteral(MKA_VERSION); }
QString userAgent() { return QStringLiteral("Ultimate-Arcade-Online/") + appVersion(); }

// the update's folder in %TEMP%: the zip, the unpacked release (stage), the script and the app's lock
QString workDir() { return QDir(QDir::tempPath()).filePath(QStringLiteral("UltimateArcadeOnline-update")); }
QString zipFile() { return QDir(workDir()).filePath(QStringLiteral("update.zip")); }
QString stageDir() { return QDir(workDir()).filePath(QStringLiteral("stage")); }
QString scriptFile() { return QDir(workDir()).filePath(QStringLiteral("install.cmd")); }
QString lockFile() { return QDir(workDir()).filePath(QStringLiteral("app.lock")); }

QString native(const QString& path) { return QDir::toNativeSeparators(QDir::cleanPath(path)); }
// a folder for the script's command lines: never a backslash at the end ("D:\" would escape robocopy's closing quote)
QString folderArg(const QString& path)
{
    const QString n = native(path);
    return n.endsWith(QLatin1Char('\\')) ? n + QLatin1Char('.') : n;
}

QString systemDir()
{
    wchar_t dir[MAX_PATH] = {};
    const UINT n = GetSystemDirectoryW(dir, MAX_PATH);
    return n > 0 && n < MAX_PATH ? QString::fromWCharArray(dir, int(n)) : QStringLiteral("C:\\Windows\\System32");
}

// a build (build\<config>\app, with CMake's cache above it): git updates it, not this
bool buildFolder()
{
    return QFileInfo::exists(QCoreApplication::applicationDirPath() + QStringLiteral("/../CMakeCache.txt"));
}

// --- versions

struct Version {
    QStringList core, pre;  // the numbers (no leading zeros), the pre-release's identifiers
    bool ok = false;
};

bool digitsOnly(const QString& s)
{
    return !s.isEmpty() && std::all_of(s.begin(), s.end(), [](QChar c) { return c >= u'0' && c <= u'9'; });
}

QString noLeadingZeros(QString s)
{
    while (s.size() > 1 && s.startsWith(QLatin1Char('0')))
        s.remove(0, 1);
    return s;
}

// a pre-release's or a build's identifiers: ASCII letters, digits and hyphens, between dots
bool identifiers(const QString& s, QStringList* out)
{
    const QStringList ids = s.split(QLatin1Char('.'));
    for (const QString& id : ids) {
        const bool ok = !id.isEmpty() && std::all_of(id.begin(), id.end(), [](QChar c) {
            return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || c == u'-';
        });
        if (!ok)
            return false;
    }
    if (out)
        *out = ids;
    return true;
}

Version parseVersion(const QString& text)
{
    QString s = text.trimmed();
    if (s.startsWith(QLatin1Char('v'), Qt::CaseInsensitive))
        s.remove(0, 1);
    Version v;
    const qsizetype plus = s.indexOf(QLatin1Char('+'));
    if (plus >= 0) {
        if (!identifiers(s.mid(plus + 1), nullptr))
            return {};
        s.truncate(plus);
    }
    const qsizetype dash = s.indexOf(QLatin1Char('-'));
    if (dash >= 0) {
        if (!identifiers(s.mid(dash + 1), &v.pre))
            return {};
        for (QString& id : v.pre)
            if (digitsOnly(id))
                id = noLeadingZeros(id);
        s.truncate(dash);
    }
    for (const QString& part : s.split(QLatin1Char('.'))) {
        if (!digitsOnly(part))
            return {};
        v.core << noLeadingZeros(part);
    }
    v.ok = true;
    return v;
}

// two numbers without leading zeros, of any length
int compareNumbers(const QString& a, const QString& b)
{
    if (a.size() != b.size())
        return a.size() < b.size() ? -1 : 1;
    const int c = a.compare(b);
    return (c > 0) - (c < 0);
}

// --- the release

// the players' zip among a release's assets: <prefix><version>-windows.zip with the release's own version, uploaded,
// of a sane size, with a link; {} if it has none
QJsonObject playersZip(const QJsonArray& assets, const QString& version)
{
    const QString suffix = QString::fromLatin1(kZipSuffix);
    for (const QJsonValue& value : assets) {
        const QJsonObject a = value.toObject();
        const QString name = a.value(QStringLiteral("name")).toString();
        bool named = false;
        for (const char* prefix : kZipPrefixes) {
            const QString p = QString::fromLatin1(prefix);
            if (name.size() > p.size() + suffix.size() && name.startsWith(p, Qt::CaseInsensitive) &&
                name.endsWith(suffix, Qt::CaseInsensitive)) {
                const QString v = name.mid(p.size(), name.size() - p.size() - suffix.size());
                named = Updater::validVersion(v) && Updater::compareVersions(v, version) == 0;
            }
            if (named)
                break;
        }
        const double size = a.value(QStringLiteral("size")).toDouble();
        const QString state = a.value(QStringLiteral("state")).toString(QStringLiteral("uploaded"));
        if (named && state == QLatin1String("uploaded") && size > 0 && size < kMaxZip &&
            !a.value(QStringLiteral("browser_download_url")).toString().isEmpty())
            return a;
    }
    return {};
}

// the program a release starts with: one named as this one, else the only .exe at its top; "" if neither
QString programIn(const QString& root)
{
    const QString mine = QFileInfo(QCoreApplication::applicationFilePath()).fileName();
    if (QFileInfo(QDir(root).filePath(mine)).isFile())
        return mine;
    const QStringList exes = QDir(root).entryList({QStringLiteral("*.exe")}, QDir::Files);
    return exes.size() == 1 ? exes.first() : QString();
}

// a program running from `dir` other than this one (another copy of the app, which would keep its files from being
// replaced): its file name, "" if none
QString runningFrom(const QString& dir)
{
    const QString want = QDir::cleanPath(QDir(dir).absolutePath());
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return {};
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    std::vector<wchar_t> path(32768);
    QString found;
    for (BOOL more = Process32FirstW(snap, &entry); more && found.isEmpty(); more = Process32NextW(snap, &entry)) {
        if (entry.th32ProcessID == GetCurrentProcessId())
            continue;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
        if (!process)
            continue;
        DWORD size = DWORD(path.size());
        if (QueryFullProcessImageNameW(process, 0, path.data(), &size)) {
            const QFileInfo image(QString::fromWCharArray(path.data(), int(size)));
            if (QDir::cleanPath(image.absolutePath()).compare(want, Qt::CaseInsensitive) == 0)
                found = image.fileName();
        }
        CloseHandle(process);
    }
    CloseHandle(snap);
    return found;
}

}  // namespace

Updater::Updater(QObject* parent) : QObject(parent), net_(new QNetworkAccessManager(this))
{
    const QStringList args = QCoreApplication::arguments();
    auto value = [&args](const char* name) {
        const qsizetype i = args.indexOf(QString::fromLatin1(name));
        return i >= 0 && i + 1 < args.size() ? args.at(i + 1) : QString();
    };
    testList_ = value("--update-test");
    testDir_ = value("--update-dir");
    if (!testDir_.isEmpty())
        testDir_ = QDir::cleanPath(QDir(testDir_).absolutePath());
    // started by an update's script, which says how its copy went (and the version before)
    if (args.contains(QStringLiteral("--updated"))) {
        QTimer::singleShot(1500, this, [this] {
            applog::write(QStringLiteral("update: started as %1 after the update").arg(appVersion()));
            emit notice(QStringLiteral("Updated to %1").arg(appVersion()));
        });
    } else if (args.contains(QStringLiteral("--update-failed"))) {
        QTimer::singleShot(1500, this, [this] {
            applog::write(QStringLiteral("update: the script could not replace every file (update.log)"));
            emit notice(QStringLiteral("The update did not finish: close any other copy of the app, then update again"));
        });
    }
    QTimer::singleShot(0, this, &Updater::checkAtStart);
    QTimer::singleShot(30000, this, &Updater::cleanUp);
}

Updater::~Updater()
{
    // the app closing in the middle of a download or unpacking: its files go. After install() the lock stays open on
    // purpose: this process's end closes it, and the script waits for that
    if (phase_ == Phase::Downloading || phase_ == Phase::Unpacking)
        stopWork();
}

QString Updater::state() const
{
    switch (phase_) {
    case Phase::Idle:
        return QStringLiteral("idle");
    case Phase::Checking:
        return QStringLiteral("checking");
    case Phase::Available:
        return QStringLiteral("available");
    case Phase::Downloading:
        return QStringLiteral("downloading");
    case Phase::Unpacking:
        return QStringLiteral("unpacking");
    case Phase::Ready:
        return QStringLiteral("ready");
    case Phase::Restarting:
        return QStringLiteral("restarting");
    case Phase::Failed:
        return QStringLiteral("failed");
    }
    return QStringLiteral("idle");
}

QString Updater::version() const { return release_.value(QStringLiteral("version")).toString(); }
QString Updater::currentVersion() const { return appVersion(); }
double Updater::total() const { return release_.value(QStringLiteral("size")).toDouble(); }
QString Updater::targetDir() const { return testDir_.isEmpty() ? QCoreApplication::applicationDirPath() : testDir_; }

void Updater::setPhase(Phase phase)
{
    if (phase_ == phase)
        return;
    phase_ = phase;
    emit changed();
}

// --- versions, the release, the notes

bool Updater::validVersion(const QString& v) { return parseVersion(v).ok; }

int Updater::compareVersions(const QString& a, const QString& b)
{
    const Version x = parseVersion(a), y = parseVersion(b);
    if (!x.ok || !y.ok)
        return x.ok == y.ok ? 0 : (x.ok ? 1 : -1);
    for (qsizetype i = 0; i < std::max(x.core.size(), y.core.size()); i++) {
        const int c = compareNumbers(i < x.core.size() ? x.core[i] : QStringLiteral("0"),
                                     i < y.core.size() ? y.core[i] : QStringLiteral("0"));
        if (c)
            return c;
    }
    // a pre-release comes before its release; two go identifier by identifier (numbers as numbers, and before
    // words), the shorter first when the longer begins with it
    if (x.pre.isEmpty() || y.pre.isEmpty())
        return x.pre.isEmpty() == y.pre.isEmpty() ? 0 : (x.pre.isEmpty() ? 1 : -1);
    for (qsizetype i = 0; i < std::min(x.pre.size(), y.pre.size()); i++) {
        const QString &p = x.pre[i], &q = y.pre[i];
        const bool pn = digitsOnly(p), qn = digitsOnly(q);
        int c;
        if (pn && qn) {
            c = compareNumbers(p, q);
        } else if (pn != qn) {
            c = pn ? -1 : 1;
        } else {
            const int r = p.compare(q);
            c = (r > 0) - (r < 0);
        }
        if (c)
            return c;
    }
    return x.pre.size() == y.pre.size() ? 0 : (x.pre.size() < y.pre.size() ? -1 : 1);
}

QJsonObject Updater::pick(const QByteArray& json, const QString& than)
{
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !doc.isArray())
        return {};
    static const QRegularExpression sha256(QStringLiteral("\\Asha256:([0-9a-fA-F]{64})\\z"));
    QJsonObject best;
    for (const QJsonValue& value : doc.array()) {
        const QJsonObject r = value.toObject();
        QString version = r.value(QStringLiteral("tag_name")).toString().trimmed();
        if (r.value(QStringLiteral("draft")).toBool() || !validVersion(version))
            continue;
        if (version.startsWith(QLatin1Char('v'), Qt::CaseInsensitive))
            version.remove(0, 1);
        if (compareVersions(version, than) <= 0 ||
            (!best.isEmpty() && compareVersions(version, best.value(QStringLiteral("version")).toString()) <= 0))
            continue;
        const QJsonObject zip = playersZip(r.value(QStringLiteral("assets")).toArray(), version);
        if (zip.isEmpty())
            continue;
        // GitHub's SHA-256 of the file, when it lists one ("sha256:<hex>")
        const QRegularExpressionMatch digest = sha256.match(zip.value(QStringLiteral("digest")).toString());
        best = QJsonObject{
            {QStringLiteral("version"), version},
            {QStringLiteral("notes"), r.value(QStringLiteral("body")).toString()},
            {QStringLiteral("url"), zip.value(QStringLiteral("browser_download_url")).toString()},
            {QStringLiteral("size"), zip.value(QStringLiteral("size")).toDouble()},
            {QStringLiteral("sha256"), digest.hasMatch() ? digest.captured(1).toLower() : QString()},
            {QStringLiteral("name"), zip.value(QStringLiteral("name")).toString()},
            {QStringLiteral("page"), r.value(QStringLiteral("html_url")).toString()},
        };
    }
    return best;
}

QString Updater::summary(const QString& body, int lines)
{
    QString text = body;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(QLatin1Char('\r'), QLatin1Char('\n'));
    const QStringList all = text.split(QLatin1Char('\n'));
    static const QRegularExpression heading(QStringLiteral("\\A#{1,6}\\s+(.*?)[\\s#]*\\z"));
    static const QRegularExpression isNew(QStringLiteral("\\bnew\\b"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression bullet(QStringLiteral("\\A[-*+]\\s+"));
    static const QRegularExpression link(QStringLiteral("!?\\[([^\\]]*)\\]\\([^)]*\\)"));
    static const QRegularExpression rule(QStringLiteral("\\A([-*_]\\s*){3,}\\z"));
    // from the "New in ..." (or "What's new") heading when there is one: above it is what the app is
    qsizetype from = 0;
    for (qsizetype i = 0; i < all.size(); i++) {
        const QRegularExpressionMatch m = heading.match(all[i].trimmed());
        if (m.hasMatch() && isNew.match(m.captured(1)).hasMatch()) {
            from = i;
            break;
        }
    }
    QStringList out;
    bool code = false, comment = false;
    for (qsizetype i = from; i < all.size() && out.size() < lines; i++) {
        QString l = all[i].trimmed();
        if (l.startsWith(QLatin1String("```"))) {
            code = !code;
            continue;
        }
        if (comment || l.startsWith(QLatin1String("<!--"))) {
            comment = !l.contains(QLatin1String("-->"));
            continue;
        }
        // code, tables, rules and HTML say little in a few lines
        if (code || l.isEmpty() || l.startsWith(QLatin1Char('|')) || l.startsWith(QLatin1Char('<')) ||
            rule.match(l).hasMatch())
            continue;
        if (l.startsWith(QLatin1Char('>')))
            l = l.mid(1).trimmed();
        const QRegularExpressionMatch h = heading.match(l);
        if (h.hasMatch())
            l = h.captured(1);
        else
            l.replace(bullet, QStringLiteral("\u2022  "));
        l.replace(link, QStringLiteral("\\1"));
        l.remove(QStringLiteral("**")).remove(QStringLiteral("__")).remove(QLatin1Char('`'));
        l = l.trimmed();
        if (l.isEmpty())
            continue;
        if (h.hasMatch())
            l = l.toUpper();
        if (l.size() > 300)
            l = l.left(299) + QChar(0x2026);
        out << l;
    }
    return out.join(QLatin1Char('\n'));
}

// --- the check

void Updater::checkAtStart()
{
    if (testList_.isEmpty() && buildFolder())
        return;  // a build: git updates it (--update-test checks anyway)
    check(true);
}

void Updater::check(bool quiet)
{
    if (phase_ == Phase::Downloading || phase_ == Phase::Unpacking || phase_ == Phase::Ready ||
        phase_ == Phase::Restarting)
        return;  // an update under way
    if (list_) {  // one under way already: it answers this one too
        quiet_ = quiet_ && quiet;
        return;
    }
    quiet_ = quiet;
    QNetworkRequest req(QUrl(testList_.isEmpty() ? QString::fromLatin1(kReleases) : testList_));
    req.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
    req.setRawHeader("Accept", "application/vnd.github+json");
    req.setRawHeader("X-GitHub-Api-Version", "2022-11-28");
    req.setTransferTimeout(15000);
    list_ = net_->get(req);
    connect(list_, &QNetworkReply::finished, this, &Updater::onListed);
    message_ = QStringLiteral("Checking for updates...");
    phase_ = Phase::Checking;
    prompt_ = false;
    emit changed();
}

void Updater::onListed()
{
    QNetworkReply* reply = list_;
    list_ = nullptr;
    if (!reply)
        return;
    reply->deleteLater();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray body = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
    QString problem;
    if (reply->error() != QNetworkReply::NoError || status != 200) {
        problem = status == 403 || status == 429 ? QStringLiteral("GitHub allows 60 checks an hour, try again later")
                  : status == 404               ? QStringLiteral("GitHub did not find the app's releases")
                                                : QStringLiteral("GitHub could not be reached");
        applog::write(QStringLiteral("update: the check failed (HTTP %1, %2)").arg(status).arg(reply->errorString()));
    } else if (!QJsonDocument::fromJson(body).isArray()) {
        problem = QStringLiteral("GitHub's answer was not a list of releases");
        applog::write(QStringLiteral("update: the check's answer is not a list of releases (%1 bytes)").arg(body.size()));
    }
    if (!problem.isEmpty()) {
        message_ = QStringLiteral("Could not check for updates: %1.").arg(problem);
        phase_ = release_.isEmpty() ? Phase::Idle : Phase::Available;
        emit changed();
        if (!quiet_)
            emit notice(message_);
        return;
    }
    const QJsonObject found = pick(body, appVersion());
    if (found.isEmpty()) {
        release_ = {};
        notes_.clear();
        message_ = QStringLiteral("%1 is the newest version.").arg(appVersion());
        phase_ = Phase::Idle;
        emit changed();
        applog::write(QStringLiteral("update: checked, nothing newer than %1").arg(appVersion()));
        if (!quiet_)
            emit notice(message_);
        return;
    }
    release_ = found;
    notes_ = summary(found.value(QStringLiteral("notes")).toString());
    error_.clear();
    message_ = QStringLiteral("Version %1 is out.").arg(version());
    phase_ = Phase::Available;
    prompt_ = true;
    emit changed();
    applog::write(QStringLiteral("update: %1 is out (%2, %3 bytes)")
                      .arg(version(), found.value(QStringLiteral("url")).toString())
                      .arg(qint64(total())));
}

// --- the download and the unpacking

void Updater::update()
{
    if (release_.isEmpty() || (phase_ != Phase::Available && phase_ != Phase::Failed))
        return;
    error_.clear();
    const QString url = release_.value(QStringLiteral("url")).toString();
    // GitHub's links are https; --update-test's may be plain http to this PC
    static const QRegularExpression local(QStringLiteral("\\Ahttp://(127\\.0\\.0\\.1|localhost)(:[0-9]+)?/"));
    if (!url.startsWith(QLatin1String("https://")) && (testList_.isEmpty() || !local.match(url).hasMatch())) {
        fail(QStringLiteral("The release's download link is not a secure (https) one. Nothing was changed."));
        return;
    }
    if (testDir_.isEmpty() && buildFolder()) {
        fail(QStringLiteral("This is a build folder: it updates with git, not here."));
        return;
    }
    // the app's folder must take new files (not one only an administrator may change)
    QFile probe(QDir(targetDir()).filePath(QStringLiteral("update-write-test.tmp")));
    if (!probe.open(QIODevice::WriteOnly)) {
        fail(QStringLiteral("The app cannot write to its folder (%1). Move the app's folder somewhere you can write to, "
                            "such as Documents, or download the new version from GitHub.")
                 .arg(native(targetDir())));
        return;
    }
    probe.close();
    probe.remove();
    stopWork();  // what an earlier try left
    file_.setFileName(zipFile() + QStringLiteral(".part"));
    if (!QDir().mkpath(workDir()) || !file_.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        fail(QStringLiteral("Could not write %1. Nothing was changed.").arg(native(file_.fileName())));
        return;
    }
    received_ = 0;
    writeFailed_ = false;
    hash_.reset();
    QNetworkRequest req{QUrl(url)};
    req.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
    req.setRawHeader("Accept", "application/octet-stream");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(30000);  // a stall, not the whole download
    download_ = net_->get(req);
    connect(download_, &QNetworkReply::readyRead, this, &Updater::onData);
    connect(download_, &QNetworkReply::finished, this, &Updater::onDownloaded);
    phase_ = Phase::Downloading;
    prompt_ = true;
    emit changed();
    emit progressChanged();
    applog::write(QStringLiteral("update: downloading %1 from %2").arg(version(), url));
}

void Updater::onData()
{
    if (!download_)
        return;
    const QByteArray data = download_->readAll();
    if (data.isEmpty())
        return;
    received_ += data.size();
    if (double(received_) > total()) {  // more than the release's zip is: not it
        download_->abort();
        return;
    }
    hash_.addData(data);
    if (file_.write(data) != data.size()) {
        writeFailed_ = true;
        download_->abort();
        return;
    }
    emit progressChanged();
}

void Updater::onDownloaded()
{
    QNetworkReply* reply = download_;
    if (!reply)
        return;
    onData();  // anything not read yet
    download_ = nullptr;
    reply->deleteLater();
    file_.close();
    if (phase_ != Phase::Downloading)
        return;
    const qint64 size = qint64(total());
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString sha = QString::fromLatin1(hash_.result().toHex());
    const QString want = release_.value(QStringLiteral("sha256")).toString();
    QString problem;
    if (writeFailed_)
        problem = QStringLiteral("Could not save the download in %1 (is the disk full?).").arg(native(QDir::tempPath()));
    else if (received_ > size)
        problem = QStringLiteral("The download is bigger than the release's zip.");
    // (Qt's own text can hold the whole download address, a long one on GitHub: that goes to the log only)
    else if (status >= 300)
        problem = QStringLiteral("The download failed (HTTP %1).").arg(status);
    else if (reply->error() == QNetworkReply::OperationCanceledError ||  // the transfer timeout (later() disconnects
             reply->error() == QNetworkReply::TimeoutError)              // before it aborts)
        problem = QStringLiteral("The download timed out.");
    else if (reply->error() != QNetworkReply::NoError)
        problem = QStringLiteral("The download failed: %1.").arg(reply->errorString().left(120));
    else if (status != 200 || received_ != size)
        problem = QStringLiteral("The download is not the release's zip (its size differs).");
    else if (!want.isEmpty() && sha != want)
        problem = QStringLiteral("The download is not the release's zip (its SHA-256 differs).");
    if (!problem.isEmpty()) {
        applog::write(QStringLiteral("update: got %1 of %2 bytes (HTTP %3%4), SHA-256 %5, GitHub's %6")
                          .arg(received_)
                          .arg(size)
                          .arg(status)
                          .arg(reply->error() == QNetworkReply::NoError ? QString()
                                                                        : QStringLiteral(", ") + reply->errorString(),
                               sha, want.isEmpty() ? QStringLiteral("not listed") : want));
        fail(problem + QStringLiteral(" Nothing was changed."));
        return;
    }
    QFile::remove(zipFile());
    if (!QFile::rename(file_.fileName(), zipFile())) {
        fail(QStringLiteral("Could not write %1. Nothing was changed.").arg(native(zipFile())));
        return;
    }
    applog::write(QStringLiteral("update: %1 downloaded, %2 bytes, SHA-256 %3 (%4)")
                      .arg(version())
                      .arg(received_)
                      .arg(sha, want.isEmpty() ? QStringLiteral("GitHub lists none") : QStringLiteral("GitHub's")));
    unpack(false);
}

// Windows' own tar (Windows 10 1803 on) unpacks zips; PowerShell's Expand-Archive when it cannot
void Updater::unpack(bool powershell)
{
    QDir(stageDir()).removeRecursively();
    QDir().mkpath(stageDir());
    unzip_ = new QProcess(this);
    unzip_->setProcessChannelMode(QProcess::MergedChannels);
    unzip_->setWorkingDirectory(stageDir());
    if (powershell) {
        auto quoted = [](const QString& s) {
            return QLatin1Char('\'') + QString(s).replace(QLatin1Char('\''), QStringLiteral("''")) + QLatin1Char('\'');
        };
        unzip_->setProgram(native(systemDir() + QStringLiteral("/WindowsPowerShell/v1.0/powershell.exe")));
        unzip_->setArguments({QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-Command"),
                              QStringLiteral("$ProgressPreference = 'SilentlyContinue'; "
                                             "Expand-Archive -LiteralPath %1 -DestinationPath %2 -Force")
                                  .arg(quoted(native(zipFile())), quoted(native(stageDir())))});
    } else {
        // run in the stage folder with a relative path: what %TEMP% is called stays out of tar's command line
        unzip_->setProgram(native(systemDir() + QStringLiteral("/tar.exe")));
        unzip_->setArguments({QStringLiteral("-x"), QStringLiteral("-f"), QStringLiteral("../update.zip")});
    }
    connect(unzip_, &QProcess::finished, this, [this, powershell](int code, QProcess::ExitStatus status) {
        onUnpacked(powershell, status == QProcess::NormalExit ? code : -1);
    });
    connect(unzip_, &QProcess::errorOccurred, this, [this, powershell](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            onUnpacked(powershell, -1);
    });
    setPhase(Phase::Unpacking);
    unzip_->start();
}

void Updater::onUnpacked(bool powershell, int exitCode)
{
    if (!unzip_)
        return;
    const QString output = QString::fromLocal8Bit(unzip_->readAll()).simplified();
    unzip_->deleteLater();
    unzip_ = nullptr;
    if (phase_ != Phase::Unpacking)
        return;
    // the zip's one top folder (Ultimate-Arcade-Online-<version>), with the program in it
    const QFileInfoList top =
        QDir(stageDir()).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    const QString exe = exitCode == 0 && top.size() == 1 && top.first().isDir()
                            ? programIn(top.first().absoluteFilePath())
                            : QString();
    if (exe.isEmpty()) {
        applog::write(QStringLiteral("update: unpacking with %1 failed (exit %2, %3 entries at the top)%4")
                          .arg(powershell ? QStringLiteral("PowerShell") : QStringLiteral("tar"))
                          .arg(exitCode)
                          .arg(top.size())
                          .arg(output.isEmpty() ? QString() : QStringLiteral(": ") + output.left(400)));
        if (!powershell) {
            unpack(true);
            return;
        }
        fail(QStringLiteral("The release's zip could not be unpacked, or the app is not in it. Nothing was changed."));
        return;
    }
    root_ = top.first().absoluteFilePath();
    exe_ = exe;
    applog::write(QStringLiteral("update: %1 unpacked with %2: %3, its program %4")
                      .arg(version(), powershell ? QStringLiteral("PowerShell") : QStringLiteral("tar"),
                           top.first().fileName(), exe));
    setPhase(Phase::Ready);
}

// --- the install

void Updater::install()
{
    if (phase_ != Phase::Ready)
        return;
    // the game's own program (UltimateArcadeGame.exe) is in the same folder: it ends first, or its files could not
    // be replaced
    if (GameHost* game = GameHost::instance())
        game->shutdown();
    const QString dir = targetDir();
    const QString other = runningFrom(dir);
    if (!other.isEmpty()) {
        fail(QStringLiteral("%1 is running from the app's folder: close it, then try again.").arg(other));
        return;
    }
    // the lock: open until this process ends, and the file goes with it. The script (which does not inherit it)
    // waits for that
    HANDLE lock = CreateFileW(reinterpret_cast<const wchar_t*>(native(lockFile()).utf16()), GENERIC_WRITE, 0, nullptr,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (lock == INVALID_HANDLE_VALUE) {
        fail(QStringLiteral("Could not write %1. Nothing was changed.").arg(native(lockFile())));
        return;
    }
    const QByteArray text = QByteArray(kScript).replace("\n", "\r\n");
    QFile script(scriptFile());
    if (!script.open(QIODevice::WriteOnly | QIODevice::Truncate) || script.write(text) != text.size()) {
        CloseHandle(lock);
        fail(QStringLiteral("Could not write %1. Nothing was changed.").arg(native(scriptFile())));
        return;
    }
    script.close();
    // the script's log, a new one each update: UTF-16 (its byte order mark here, the script adds the rest)
    const QString logFile = QDir(paths::dataDir()).filePath(QStringLiteral("update.log"));
    QFile log(logFile);
    if (log.open(QIODevice::WriteOnly | QIODevice::Truncate))
        log.write("\xFF\xFE", 2);
    log.close();
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("UAO_PID"), QString::number(QCoreApplication::applicationPid()));
    env.insert(QStringLiteral("UAO_LOCK"), native(lockFile()));
    env.insert(QStringLiteral("UAO_FROM"), folderArg(root_));
    env.insert(QStringLiteral("UAO_TO"), folderArg(dir));
    env.insert(QStringLiteral("UAO_EXE"), native(QDir(dir).filePath(exe_)));
    env.insert(QStringLiteral("UAO_OLD"), appVersion());
    env.insert(QStringLiteral("UAO_NEW"), version());
    env.insert(QStringLiteral("UAO_STAGE"), native(stageDir()));
    env.insert(QStringLiteral("UAO_ZIP"), native(zipFile()));
    env.insert(QStringLiteral("UAO_LOG"), native(logFile));
    QProcess cmd;
    cmd.setProgram(native(systemDir() + QStringLiteral("/cmd.exe")));
    // no path on its command line (no quoting to get wrong): the script is in the folder it starts in. /u: what it
    // writes to the log is UTF-16
    cmd.setNativeArguments(QStringLiteral("/d /u /c .\\install.cmd"));
    cmd.setWorkingDirectory(workDir());
    cmd.setProcessEnvironment(env);
    cmd.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* a) { a->flags |= CREATE_NO_WINDOW; });
    qint64 pid = 0;
    if (!cmd.startDetached(&pid)) {
        CloseHandle(lock);
        fail(QStringLiteral("Could not start the update (%1). Nothing was changed.").arg(cmd.errorString()));
        return;
    }
    lock_ = lock;  // never closed here: this process's end closes it
    setPhase(Phase::Restarting);
    applog::write(QStringLiteral("update: installing %1 into %2 (its script is process %3); the app closes")
                      .arg(version(), native(dir))
                      .arg(pid));
    QTimer::singleShot(800, qApp, &QCoreApplication::quit);
}

void Updater::later()
{
    if (phase_ == Phase::Ready || phase_ == Phase::Restarting)
        return;  // going in
    if (phase_ == Phase::Downloading || phase_ == Phase::Unpacking) {
        stopWork();
        applog::write(QStringLiteral("update: %1 put off, its download stopped").arg(version()));
    }
    if (phase_ != Phase::Checking)
        phase_ = release_.isEmpty() ? Phase::Idle : Phase::Available;
    error_.clear();
    prompt_ = false;
    emit changed();
}

void Updater::fail(const QString& text)
{
    stopWork();
    error_ = text;
    phase_ = Phase::Failed;
    prompt_ = true;
    emit changed();
    applog::write(QStringLiteral("update: %1").arg(text));
}

void Updater::stopWork()
{
    if (QNetworkReply* reply = download_) {
        download_ = nullptr;
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
    if (QProcess* process = unzip_) {
        unzip_ = nullptr;
        process->disconnect(this);
        process->kill();
        process->waitForFinished(3000);
        process->deleteLater();
    }
    file_.close();
    QDir(workDir()).removeRecursively();
    received_ = 0;
    emit progressChanged();
}

void Updater::cleanUp()
{
    if (phase_ == Phase::Downloading || phase_ == Phase::Unpacking || phase_ == Phase::Ready ||
        phase_ == Phase::Restarting)
        return;
    QDir dir(workDir());
    if (!dir.exists())
        return;
    // anything changed in the last ten minutes: an update may be going in (its script, another copy's download)
    const QDateTime recent = QDateTime::currentDateTime().addSecs(-600);
    for (const QFileInfo& f : dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System))
        if (f.lastModified() > recent)
            return;
    if (dir.removeRecursively())
        applog::write(QStringLiteral("update: what an earlier update left in %1 deleted").arg(native(dir.path())));
}

// --- --update-selftest

int Updater::selfTest()
{
    int passed = 0, failed = 0;
    auto expect = [&](bool ok, const QString& what) {
        fprintf(stdout, "%s  %s\n", ok ? "ok  " : "FAIL", what.toUtf8().constData());
        (ok ? passed : failed)++;
    };
    auto s = [](const char* text) { return QString::fromLatin1(text); };

    // the version order
    struct Order {
        const char *a, *b;
        int want;
    };
    const Order orders[] = {
        {"0.2.0", "0.1.10", 1}, {"0.1.10", "0.1.2", 1}, {"0.2.0", "0.1.2", 1}, {"v0.2.0", "v0.1.10", 1},
        {"v0.1.10", "0.1.2", 1}, {"0.2.0", "v0.1.2", 1}, {"0.2.0", "v0.2.0", 0}, {"v0.2.0", "0.2.0", 0},
        {"V0.2.0", "0.2.0", 0}, {"0.2", "0.2.0", 0}, {"0.02.00", "0.2.0", 0}, {"1.0.0", "0.99.99", 1},
        {"0.10.0", "0.9.9", 1}, {"10.0.0", "9.0.0", 1}, {"0.1.2.1", "0.1.2", 1},
        {"12345678901234567890.0", "9999999999999999999.9", 1}, {"1.0.0-beta", "1.0.0", -1},
        {"1.0.0-alpha", "1.0.0-beta", -1}, {"1.0.0-beta.2", "1.0.0-beta.11", -1}, {"1.0.0-alpha", "1.0.0-alpha.1", -1},
        {"1.0.0-1", "1.0.0-alpha", -1}, {"1.0.0-rc.1", "0.9.0", 1}, {"1.0.0+build.5", "1.0.0", 0},
        {"0.2.0", "nightly", 1},
    };
    for (const Order& o : orders) {
        const int there = compareVersions(s(o.a), s(o.b)), back = compareVersions(s(o.b), s(o.a));
        expect(there == o.want && back == -o.want,
               QStringLiteral("%1 %2 %3").arg(s(o.a), s(o.want > 0 ? ">" : o.want < 0 ? "<" : "=="), s(o.b)));
    }
    for (const char* v : {"0.2.0", "v0.2.0", "1", "0.1.10", "1.0.0-beta.1", "1.0.0+20261214", "1.0.0-rc.1+b2"})
        expect(validVersion(s(v)), QStringLiteral("\"%1\" is a version").arg(s(v)));
    for (const char* v : {"", "v", "nightly", "1..2", "1.2.x", ".1", "1.", "1.0.0-", "1.0.0+", "1.0.0-be ta",
                          "0.2.0 beta", "-1.0", "vv1"})
        expect(!validVersion(s(v)), QStringLiteral("\"%1\" is not a version").arg(s(v)));

    // the release offered, from a list as GitHub gives it: drafts, releases without the players' zip (or with it
    // not uploaded yet, or another version's) and older versions left out; the newest by version wherever it is in
    // the list; either name of the zip
    const QByteArray list = R"json([
      {"tag_name": "v0.1.10", "draft": false, "prerelease": true, "body": "older",
       "assets": [{"name": "MK-Arcade-Online-0.1.10-windows.zip", "size": 100, "state": "uploaded",
                   "browser_download_url": "https://example.com/a.zip"}]},
      {"tag_name": "v0.3.0", "draft": true, "prerelease": true, "body": "a draft",
       "assets": [{"name": "Ultimate-Arcade-Online-0.3.0-windows.zip", "size": 100, "state": "uploaded",
                   "browser_download_url": "https://example.com/b.zip"}]},
      {"tag_name": "v0.2.5", "draft": false, "prerelease": true, "body": "no players' zip",
       "assets": [{"name": "Ultimate-Arcade-Online-0.2.5-linux.tar.gz", "size": 100, "state": "uploaded",
                   "browser_download_url": "https://example.com/c.tgz"}]},
      {"tag_name": "v0.2.4", "draft": false, "prerelease": true, "body": "its zip still uploading",
       "assets": [{"name": "Ultimate-Arcade-Online-0.2.4-windows.zip", "size": 100, "state": "new",
                   "browser_download_url": "https://example.com/d.zip"}]},
      {"tag_name": "v0.2.3", "draft": false, "prerelease": true, "body": "another version's zip",
       "assets": [{"name": "Ultimate-Arcade-Online-0.2.2-windows.zip", "size": 100, "state": "uploaded",
                   "browser_download_url": "https://example.com/e.zip"}]},
      {"tag_name": "v0.2.0", "draft": false, "prerelease": true, "body": "## New in 0.2.0\n- It updates",
       "html_url": "https://example.com/v0.2.0",
       "assets": [{"name": "Ultimate-Arcade-Online-0.2.0-windows.zip", "size": 31000000, "state": "uploaded",
                   "digest": "sha256:0E94FFF352767BC952D8691CC92613ED6F99E933826C29B4927B04A1682434D5",
                   "browser_download_url": "https://example.com/f.zip"}]},
      {"tag_name": "nightly", "draft": false, "prerelease": true, "body": "not a version",
       "assets": [{"name": "Ultimate-Arcade-Online-nightly-windows.zip", "size": 100, "state": "uploaded",
                   "browser_download_url": "https://example.com/g.zip"}]},
      {"tag_name": "v0.1.2", "draft": false, "prerelease": true, "body": "older",
       "assets": [{"name": "MK-Arcade-Online-0.1.2-windows.zip", "size": 100, "state": "uploaded",
                   "browser_download_url": "https://example.com/h.zip"}]}
    ])json";
    QJsonObject r = pick(list, s("0.1.2"));
    expect(r.value(s("version")).toString() == s("0.2.0") &&
               r.value(s("name")).toString() == s("Ultimate-Arcade-Online-0.2.0-windows.zip") &&
               r.value(s("url")).toString() == s("https://example.com/f.zip") &&
               r.value(s("size")).toDouble() == 31000000 &&
               r.value(s("sha256")).toString() == s("0e94fff352767bc952d8691cc92613ed6f99e933826c29b4927b04a1682434d5") &&
               r.value(s("page")).toString() == s("https://example.com/v0.2.0") &&
               r.value(s("notes")).toString() == s("## New in 0.2.0\n- It updates"),
           s("pick: 0.2.0, past a draft 0.3.0, a 0.2.5 without the zip, a 0.2.4 still uploading, a 0.2.3 with 0.2.2's "
             "zip, a \"nightly\""));
    expect(pick(list, s("v0.1.10")).value(s("version")).toString() == s("0.2.0"), s("pick: 0.2.0 for a v0.1.10"));
    expect(pick(list, s("0.2.0")).isEmpty() && pick(list, s("v0.2.0")).isEmpty() && pick(list, s("0.2.1")).isEmpty(),
           s("pick: nothing for 0.2.0, v0.2.0 or 0.2.1"));
    r = pick(R"json([
      {"tag_name": "v0.1.2", "draft": false, "body": "",
       "assets": [{"name": "MK-Arcade-Online-0.1.2-windows.zip", "size": 30622033, "state": "uploaded",
                   "browser_download_url": "https://example.com/0.1.2.zip"}]},
      {"tag_name": "v0.1.10", "draft": false, "body": "",
       "assets": [{"name": "MK-Arcade-Online-0.1.10-windows.zip", "size": 30700000, "state": "uploaded",
                   "browser_download_url": "https://example.com/0.1.10.zip"}]}
    ])json",
             s("0.1.2"));
    expect(r.value(s("version")).toString() == s("0.1.10") &&
               r.value(s("name")).toString() == s("MK-Arcade-Online-0.1.10-windows.zip") &&
               r.value(s("sha256")).toString().isEmpty(),
           s("pick: 0.1.10 (the zip's old name, no SHA-256 listed) for a 0.1.2"));
    expect(pick("[]", s("0.1.2")).isEmpty() && pick(R"({"message": "Not Found"})", s("0.1.2")).isEmpty() &&
               pick("not json", s("0.1.2")).isEmpty(),
           s("pick: nothing from an empty list, GitHub's error answer or not JSON"));

    // the notes' first lines
    const QString notes = summary(QStringLiteral("The arcade games in one app.\r\n\r\n## New in 0.2.0\r\n\r\n"
                                                 "- **Updates** in the app, from [GitHub](https://github.com)\r\n"
                                                 "* A `fix`\r\n\r\n## Get started\r\n\r\n1. Download\r\n2. Unzip\r\n"),
                                  5);
    expect(notes == QStringLiteral("NEW IN 0.2.0\n\u2022  Updates in the app, from GitHub\n\u2022  A fix\nGET STARTED\n"
                                   "1. Download"),
           s("summary: from the \"New in\" heading, markup off, 5 lines"));
    expect(summary(s("Fixes.\n\n| a | b |\n|---|---|\n\n---\n> More.")) == s("Fixes.\nMore."),
           s("summary: no \"New in\" heading: from the top, without tables and rules"));

    fprintf(stdout, "%d passed, %d failed\n", passed, failed);
    fflush(stdout);
    return failed ? 1 : 0;
}
