#include "CrashNote.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QFile>
#include <QRegularExpression>
#include <QTimer>

#include <windows.h>
#include <dbghelp.h>

namespace crashnote {
namespace {

using MiniDumpFn = BOOL(WINAPI*)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION,
                                 PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);

// all the filter reads, prepared before any crash
char g_program[12] = "?";
wchar_t g_txt[MAX_PATH + 16] = L"";
wchar_t g_dmp[MAX_PATH + 16] = L"";
// what is played: written by the main thread, read by the filter (a note written while it changes may name the last
// game or the next one)
char g_set[12] = "";
char g_mode[28] = "start";
DWORD g_mainThread = 0;
volatile DWORD g_gameThread = 0;
MiniDumpFn g_miniDump = nullptr;
char g_buf[1024];
wchar_t g_module[MAX_PATH];
volatile LONG g_once = 0;
long long g_testFrame = -1;  // MKA_TEST_CRASH: the game thread's frame to crash at
bool g_testMain = false;

// text into g_buf, without the C runtime
struct Out {
    char* p = g_buf;
    char* const end = g_buf + sizeof g_buf;
    void s(const char* t)
    {
        while (*t && p < end)
            *p++ = *t++;
    }
    void num(unsigned long long v, unsigned base, int digits)
    {
        char d[24];
        int n = 0;
        do {
            d[n++] = "0123456789ABCDEF"[v % base];
            v /= base;
        } while (v && n < 24);
        while (n < digits && n < 24)
            d[n++] = '0';
        while (n && p < end)
            *p++ = d[--n];
    }
    void hex(unsigned long long v, int digits = 1) { num(v, 16, digits); }
    void dec(unsigned long long v, int digits = 1) { num(v, 10, digits); }
};

void Copy(char* dst, size_t cap, const QString& text)
{
    const QByteArray a = text.toLatin1();
    size_t n = 0;
    for (; n + 1 < cap && n < size_t(a.size()); n++)
        dst[n] = a[qsizetype(n)] >= 0x20 && a[qsizetype(n)] < 0x7F ? a[qsizetype(n)] : '?';
    dst[n] = 0;
}

void SetPaths(const wchar_t* dir)
{
    const size_t len = wcslen(dir);
    if (len == 0 || len > MAX_PATH - 1) {
        g_txt[0] = g_dmp[0] = 0;
        return;
    }
    for (wchar_t* out : {g_txt, g_dmp}) {
        wmemcpy(out, dir, len);
        out[len] = 0;
        if (out[len - 1] != L'\\' && out[len - 1] != L'/')
            wcscat_s(out, MAX_PATH + 16, L"\\");
        wcscat_s(out, MAX_PATH + 16, out == g_txt ? L"crash.txt" : L"crash.dmp");
    }
}

void Write(const wchar_t* path, const char* data, DWORD size)
{
    const HANDLE h = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                                 nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return;
    DWORD written = 0;
    WriteFile(h, data, size, &written, nullptr);
    CloseHandle(h);
}

LONG WINAPI Filter(EXCEPTION_POINTERS* ep)
{
    // a second thread falling over while the first writes waits: the first one's return ends the process
    if (InterlockedExchange(&g_once, 1) != 0) {
        Sleep(INFINITE);
        return EXCEPTION_CONTINUE_SEARCH;
    }
    if (g_txt[0] == 0)
        return EXCEPTION_CONTINUE_SEARCH;
    const EXCEPTION_RECORD* rec = ep->ExceptionRecord;
    const DWORD thread = GetCurrentThreadId();
    Out o;
    SYSTEMTIME t;
    GetLocalTime(&t);
    o.s("program: ");
    o.s(g_program);
    o.s("\r\nversion: " MKA_VERSION "\r\ntime: ");
    o.dec(t.wYear, 4), o.s("-"), o.dec(t.wMonth, 2), o.s("-"), o.dec(t.wDay, 2), o.s(" ");
    o.dec(t.wHour, 2), o.s(":"), o.dec(t.wMinute, 2), o.s(":"), o.dec(t.wSecond, 2);
    o.s("\r\ncode: ");
    o.hex(rec->ExceptionCode, 8);
    o.s("\r\nwhere: ");
    HMODULE mod = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           static_cast<LPCWSTR>(rec->ExceptionAddress), &mod) &&
        GetModuleFileNameW(mod, g_module, MAX_PATH)) {
        const wchar_t* name = g_module;
        for (const wchar_t* c = g_module; *c; c++)
            if (*c == L'\\' || *c == L'/')
                name = c + 1;
        for (int i = 0; name[i] && i < 60; i++) {
            const char ch = name[i] >= 0x20 && name[i] < 0x7F ? char(name[i]) : '?';
            const char one[2] = {ch, 0};
            o.s(one);
        }
        o.s("+");
        o.hex(reinterpret_cast<ULONG_PTR>(rec->ExceptionAddress) - reinterpret_cast<ULONG_PTR>(mod));
    } else {
        o.s("address ");
        o.hex(reinterpret_cast<ULONG_PTR>(rec->ExceptionAddress));
    }
    o.s("\r\nthread: ");
    if (thread == g_gameThread)
        o.s("game");
    else if (thread == g_mainThread)
        o.s("main");
    else
        o.dec(thread);
    if (rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && rec->NumberParameters >= 2) {
        o.s(rec->ExceptionInformation[0] == 0 ? "\r\naccess: read of " : rec->ExceptionInformation[0] == 8 ? "\r\naccess: run at "
                                                                                                       : "\r\naccess: write to ");
        o.hex(rec->ExceptionInformation[1]);
    }
    o.s("\r\ngame: ");
    o.s(g_set);
    o.s("\r\nduring: ");
    o.s(g_mode);
    o.s("\r\n");
    Write(g_txt, g_buf, DWORD(o.p - g_buf));
    if (g_miniDump) {
        const HANDLE h = CreateFileW(g_dmp, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            MINIDUMP_EXCEPTION_INFORMATION info{thread, ep, FALSE};
            g_miniDump(GetCurrentProcess(), GetCurrentProcessId(), h, MiniDumpNormal, &info, nullptr, nullptr);
            CloseHandle(h);
        }
    }
    return EXCEPTION_EXECUTE_HANDLER;  // the process ends with the exception's code (the launcher's notice shows it)
}

[[noreturn]] void TestCrash()
{
    volatile int* volatile nowhere = nullptr;
    *nowhere = 1;
    for (;;)
        Sleep(INFINITE);
}

}  // namespace

void install(const char* program)
{
    lstrcpynA(g_program, program, int(sizeof g_program));
    g_mainThread = GetCurrentThreadId();
    wchar_t dir[MAX_PATH + 1];
    DWORD n = GetEnvironmentVariableW(L"MKA_DATA_DIR", dir, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        n = GetEnvironmentVariableW(L"APPDATA", dir, MAX_PATH - 32);
        if (n > 0 && n < MAX_PATH - 32)
            wcscat_s(dir, L"\\Ultimate Arcade Online");
        else
            dir[0] = 0;
    }
    SetPaths(dir);
    if (const HMODULE dbghelp = LoadLibraryExW(L"dbghelp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32))
        g_miniDump = reinterpret_cast<MiniDumpFn>(GetProcAddress(dbghelp, "MiniDumpWriteDump"));
    char test[32];
    n = GetEnvironmentVariableA("MKA_TEST_CRASH", test, sizeof test);
    if (n > 0 && n < sizeof test) {
        if (lstrcmpA(test, program) == 0)
            g_testFrame = 300;
        char main[32];
        lstrcpynA(main, program, 24);
        lstrcatA(main, "-main");
        g_testMain = lstrcmpA(test, main) == 0;
    }
    SetUnhandledExceptionFilter(Filter);
}

void setDataDir(const QString& dir)
{
    SetPaths(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(dir).utf16()));
}

void setDuring(const QString& set, const QString& mode)
{
    Copy(g_set, sizeof g_set, set);
    Copy(g_mode, sizeof g_mode, mode);
}

void setGameThread()
{
    g_gameThread = GetCurrentThreadId();
}

void maybeCrashGame(quint64 frame)
{
    if (g_testFrame >= 0 && frame == quint64(g_testFrame))
        TestCrash();
}

void armMainCrash()
{
    if (g_testMain)
        QTimer::singleShot(3000, [] { TestCrash(); });
}

bool waiting(Note* note)
{
    if (g_txt[0] == 0)
        return false;
    QFile f(QString::fromWCharArray(g_txt));
    if (!f.open(QIODevice::ReadOnly))
        return false;
    if (!note)
        return true;
    QHash<QString, QString> v;
    for (const QByteArray& line : f.read(4096).split('\n')) {
        const QString l = QString::fromLatin1(line).trimmed();
        if (const qsizetype at = l.indexOf(QStringLiteral(": ")); at > 0)
            v.insert(l.left(at), l.mid(at + 2));
    }
    // plain ASCII, no paths: only the module's file name is in it
    static const QRegularExpression notPrintable(QStringLiteral("[^\\x20-\\x7E]"));
    auto plain = [](QString s, int max) { return s.replace(notPrintable, QStringLiteral("?")).left(max); };
    static const QStringList games = {QStringLiteral("mk"), QStringLiteral("mk2"), QStringLiteral("mk3"),
                                      QStringLiteral("umk3")};
    const QString game = v.value(QStringLiteral("game"));
    QString during = v.value(QStringLiteral("during"));
    // the server takes a crash only with one of the four games: a crash before any was chosen goes as UMK3's
    if (!games.contains(game))
        during += QStringLiteral(", no game");
    note->game = games.contains(game) ? game : QStringLiteral("umk3");
    note->code = plain(v.value(QStringLiteral("code")), 16);
    const QString thread = v.value(QStringLiteral("thread"));
    note->where = plain(QStringLiteral("%1 on %2, in %3")
                            .arg(v.value(QStringLiteral("where")),
                                 thread == QLatin1String("game") || thread == QLatin1String("main")
                                     ? QStringLiteral("the %1 thread").arg(thread)
                                     : QStringLiteral("thread %1").arg(thread),
                                 v.value(QStringLiteral("program")) == QLatin1String("game")
                                     ? QStringLiteral("the game's program")
                                     : QStringLiteral("the launcher")),
                        160);
    note->during = plain(during, 40);
    return !note->code.isEmpty();
}

void markSent()
{
    const QString txt = QString::fromWCharArray(g_txt);
    const QString sent = QFileInfo(txt).absolutePath() + QStringLiteral("/crash-sent.txt");
    QFile::remove(sent);
    QFile::rename(txt, sent);
}

}  // namespace crashnote
