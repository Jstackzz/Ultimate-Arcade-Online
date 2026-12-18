#include "LatencyProbe.h"

#include "EmuCore.h"

#include <QCoreApplication>
#include <QFile>
#include <QMetaObject>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRandomGenerator>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

#include <SDL3/SDL.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <windows.h>

namespace {
LatencyProbe* g_probe = nullptr;
constexpr int kAgain = 30;  // the frames from a press played again without it (more than any game's own lag)

int64_t Freq()
{
    static const int64_t f = [] {
        LARGE_INTEGER q;
        QueryPerformanceFrequency(&q);
        return int64_t(q.QuadPart);
    }();
    return f;
}

double Ms(int64_t ticks) { return double(ticks) * 1000.0 / double(Freq()); }

uint32_t Fnv(const uint8_t* p, size_t n, uint32_t h = 2166136261u)
{
    for (size_t i = 0; i < n; i++)
        h = (h ^ p[i]) * 16777619u;
    return h;
}

uint32_t PictureHash(const EmuCore& core)
{
    uint32_t h = 2166136261u;
    const uint8_t* v = core.video();
    if (!v)
        return 0;
    for (int y = 0; y < core.height(); y++)
        h = Fnv(v + size_t(y) * core.pitch(), size_t(core.width()) * 4, h);
    return h;
}

template <class T>
void Release(T*& p)
{
    if (p)
        p->Release();
    p = nullptr;
}

double Median(std::vector<double> v)
{
    if (v.empty())
        return NAN;
    std::sort(v.begin(), v.end());
    const size_t n = v.size();
    return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
}
double Mean(const std::vector<double>& v)
{
    if (v.empty())
        return NAN;
    double s = 0;
    for (double x : v)
        s += x;
    return s / double(v.size());
}
}  // namespace

LatencyProbe* LatencyProbe::instance() { return g_probe; }

int64_t LatencyProbe::now()
{
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    return q.QuadPart;
}

LatencyProbe* LatencyProbe::create(const Options& options)
{
    // only the virtual controller: none of the PC's own (their drivers off before SDL's gamepads start)
    for (const char* hint : {SDL_HINT_JOYSTICK_RAWINPUT, SDL_HINT_XINPUT_ENABLED, SDL_HINT_JOYSTICK_DIRECTINPUT,
                             SDL_HINT_JOYSTICK_WGI, SDL_HINT_JOYSTICK_GAMEINPUT, SDL_HINT_JOYSTICK_HIDAPI})
        SDL_SetHint(hint, "0");
    // a display that gives no vblanks (a monitor asleep or switched off while Windows still has it) returns
    // WaitForVBlank at once; Qt's vblank thread then stalls the windows after their first frame, so the test renders
    // on Qt's timer instead and says so: its numbers up to the present hold, the screen's part can't be seen
    if (IDXGIFactory1* f = nullptr; SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&f)))) {
        IDXGIAdapter1* a = nullptr;
        if (f->EnumAdapters1(0, &a) == S_OK) {
            IDXGIOutput* o = nullptr;
            if (a->EnumOutputs(0, &o) == S_OK) {
                const int64_t t0 = now();
                for (int i = 0; i < 4; i++)
                    o->WaitForVBlank();
                LARGE_INTEGER fq;
                QueryPerformanceFrequency(&fq);
                if ((now() - t0) * 1000.0 / fq.QuadPart < 1.0) {
                    qputenv("QT_D3D_NO_VBLANK_THREAD", "1");
                    fprintf(stdout, "latency: the display gives no vblanks (asleep?): Qt's vblank thread off, and the "
                                    "screen's part won't be measured\n");
                }
                o->Release();
            }
            a->Release();
        }
        f->Release();
    }
    auto* probe = new LatencyProbe(options);
    g_probe = probe;
    return probe;
}

LatencyProbe::LatencyProbe(const Options& options) : opt_(options) {}

LatencyProbe::~LatencyProbe()
{
    stop_ = true;
    if (script_.joinable())
        script_.join();
    if (dup_.joinable())
        dup_.join();
    if (joy_)
        SDL_CloseJoystick(joy_);
    if (joyId_)
        SDL_DetachVirtualJoystick(joyId_);
    if (g_probe == this)
        g_probe = nullptr;
}

bool LatencyProbe::attachPad()
{
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    d.vendor_id = 0x045e;  // an Xbox 360 controller
    d.product_id = 0x028e;
    d.naxes = SDL_GAMEPAD_AXIS_COUNT;
    d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    d.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
    d.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
    d.name = "Latency test pad";
    joyId_ = SDL_AttachVirtualJoystick(&d);
    joy_ = joyId_ ? SDL_OpenJoystick(joyId_) : nullptr;
    if (!joy_)
        fprintf(stdout, "latency: no virtual controller: %s\n", SDL_GetError());
    return joy_ != nullptr;
}

void LatencyProbe::watch(QQuickWindow* window, QQuickItem* view)
{
    window_ = window;
    // the marker's middle on the desktop: the picture's corner in the window, in physical pixels
    const QPointF in = view->mapToScene(QPointF(kMarkSize / 2.0, kMarkSize / 2.0)) * window->devicePixelRatio();
    POINT p{LONG(std::lround(in.x())), LONG(std::lround(in.y()))};
    ClientToScreen(reinterpret_cast<HWND>(window->winId()), &p);
    markX_ = p.x;
    markY_ = p.y;
    fprintf(stdout, "latency: watching window %p (view's %p), marker at %d,%d\n", static_cast<void*>(window),
            static_cast<void*>(view->window()), markX_, markY_);
    fflush(stdout);
    QObject::connect(window, &QQuickWindow::frameSwapped, window, [this] { swapped(); }, Qt::DirectConnection);
}

void LatencyProbe::start()
{
    dup_ = std::thread([this] { duplicate(); });
    script_ = std::thread([this] { script(); });
}

QColor LatencyProbe::markColor(quint64 serial)
{
    const int lo = int(serial & 0xFF), hi = int((serial >> 8) & 0xFF);
    return QColor(lo, 255 - lo, hi);
}

void LatencyProbe::padsSeen(uint16_t p1)
{
    QMutexLocker lock(&m_);
    if (pending_ >= 0 && !presses_[size_t(pending_)].seen && (p1 & presses_[size_t(pending_)].bit))
        presses_[size_t(pending_)].seen = now();
}

void LatencyProbe::beforeFrame(EmuCore& core, uint64_t frame, uint16_t p1, uint16_t p2)
{
    const int64_t t = now();
    {
        QMutexLocker lock(&m_);
        frames_.push_back({frame, t, 0, 0});
        if (pending_ >= 0 && cap_.press < 0) {
            Press& p = presses_[size_t(pending_)];
            if ((p1 & p.bit) && !(prevP1_ & p.bit)) {
                p.read = t;
                p.frameN = int64_t(frame);
                if (p.measured) {
                    cap_.press = pending_;
                    cap_.n = frame;
                    cap_.bit = p.bit;
                    cap_.hash.clear();
                    cap_.pads.clear();
                }
                pending_ = -1;
            }
        }
    }
    prevP1_ = p1;
    if (cap_.press >= 0) {
        if (cap_.pads.empty()) {
            cap_.state.resize(core.stateSize());
            cap_.state.resize(core.saveState(cap_.state.data(), uint32_t(cap_.state.size())));
        }
        cap_.pads.push_back({p1, p2});
    }
}

void LatencyProbe::afterFrame(EmuCore& core, uint64_t frame, quint64 serial,
                              const std::function<void(uint16_t, uint16_t)>& step)
{
    const int64_t t = now();
    {
        QMutexLocker lock(&m_);
        if (!frames_.empty() && frames_.back().frame == frame) {
            frames_.back().done = t;
            frames_.back().serial = serial;
        }
    }
    if (cap_.press < 0)
        return;
    cap_.hash.push_back(PictureHash(core));
    if (cap_.hash.size() < size_t(kAgain))
        return;
    // the same frames again from the state before the press, without it: the first picture shown that differs
    // answered it (with run-ahead, the picture of a frame run ahead: the session's step plays it so)
    std::vector<uint8_t> live(core.stateSize());
    live.resize(core.saveState(live.data(), uint32_t(live.size())));
    core.loadState(cap_.state.data(), uint32_t(cap_.state.size()));
    int64_t e = -1;
    for (size_t i = 0; i < cap_.pads.size(); i++) {
        step(uint16_t(cap_.pads[i].first & ~cap_.bit), cap_.pads[i].second);
        if (PictureHash(core) != cap_.hash[i]) {
            e = int64_t(cap_.n + i);
            break;
        }
    }
    core.loadState(live.data(), uint32_t(live.size()));
    QMutexLocker lock(&m_);
    Press& p = presses_[size_t(cap_.press)];
    p.frameE = e;
    for (const Frame& f : frames_)
        if (int64_t(f.frame) == e) {
            p.done = f.done;
            p.serialE = f.serial;
        }
    cap_.press = -1;
}

void LatencyProbe::synced(quint64 serial)
{
    if (serial == lastSynced_.load())
        return;
    lastSynced_ = serial;
    const int64_t t = now();
    QMutexLocker lock(&m_);
    synced_.push_back({serial, t});
}

void LatencyProbe::swapped()
{
    const quint64 s = lastSynced_.load();
    if (s == lastSwapped_)
        return;
    lastSwapped_ = s;
    const int64_t t = now();
    QMutexLocker lock(&m_);
    swapped_.push_back({s, t});
}

void LatencyProbe::sleepMs(int ms)
{
    const int64_t until = now() + int64_t(ms) * Freq() / 1000;
    while (!stop_.load() && now() < until)
        Sleep(1);
}

void LatencyProbe::press(Press p)
{
    int index;
    {
        QMutexLocker lock(&m_);
        presses_.push_back(p);
        index = int(presses_.size()) - 1;
        pending_ = index;
        presses_.back().t0 = now();
    }
    SDL_SetJoystickVirtualButton(joy_, p.button, true);
    sleepMs(opt_.holdMs);
    SDL_SetJoystickVirtualButton(joy_, p.button, false);
    Q_UNUSED(index);
}

void LatencyProbe::script()
{
    auto gap = [this] { sleepMs(900 + int(QRandomGenerator::global()->bounded(400))); };
    auto make = [](const char* phase, int button, uint16_t bit, bool measured) {
        Press p;
        p.phase = QString::fromLatin1(phase);
        p.button = button;
        p.bit = bit;
        p.measured = measured;
        return p;
    };
    sleepMs(3000);  // the game's power-on
    press(make("start", SDL_GAMEPAD_BUTTON_START, pad::Start, false));
    sleepMs(7000);  // the coins, the start and the fighter select coming up
    // the fighter select: the cursor moves
    for (int i = 0; i < opt_.presses && !stop_.load(); i++) {
        press(i % 2 ? make("select", SDL_GAMEPAD_BUTTON_DPAD_LEFT, pad::Left, true)
                    : make("select", SDL_GAMEPAD_BUTTON_DPAD_RIGHT, pad::Right, true));
        gap();
    }
    // a fighter picked; the versus screen and the round's start
    press(make("pick", SDL_GAMEPAD_BUTTON_WEST, pad::HighPunch, false));
    sleepMs(20000);
    // the fight: HIGH PUNCH
    for (int i = 0; i < opt_.presses && !stop_.load(); i++) {
        press(make("fight", SDL_GAMEPAD_BUTTON_WEST, pad::HighPunch, true));
        gap();
    }
    // more of the fight, whose own lag may differ from a punch's (run-ahead past it skips the first frames of what a
    // press does): crouching, a step forward
    for (int i = 0; i < opt_.presses && !stop_.load(); i++) {
        press(make("crouch", SDL_GAMEPAD_BUTTON_DPAD_DOWN, pad::Down, true));
        gap();
    }
    for (int i = 0; i < opt_.presses && !stop_.load(); i++) {
        press(make("step", SDL_GAMEPAD_BUTTON_DPAD_RIGHT, pad::Right, true));
        gap();
    }
    sleepMs(1500);  // the last press's frames played again
    report();
    stop_ = true;
    QMetaObject::invokeMethod(qApp, [this] {
        if (finished)
            finished(0);
    }, Qt::QueuedConnection);
}

void LatencyProbe::duplicate()
{
    IDXGIFactory1* factory = nullptr;
    IDXGIAdapter1* adapter = nullptr;
    IDXGIOutput* output = nullptr;
    IDXGIOutput1* output1 = nullptr;
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    IDXGIOutputDuplication* dup = nullptr;
    ID3D11Texture2D* staging = nullptr;
    RECT desk{};
    auto fail = [&](const char* what, HRESULT hr) {
        QMutexLocker lock(&m_);
        dupNote_ = QStringLiteral("no desktop duplication (%1: 0x%2)").arg(QLatin1String(what)).arg(quint32(hr), 8, 16, QLatin1Char('0'));
    };
    HRESULT hr = CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory));
    if (FAILED(hr))
        return fail("factory", hr);
    for (UINT a = 0; !output && factory->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; a++) {
        for (UINT o = 0;; o++) {
            IDXGIOutput* out = nullptr;
            if (adapter->EnumOutputs(o, &out) == DXGI_ERROR_NOT_FOUND)
                break;
            DXGI_OUTPUT_DESC d{};
            out->GetDesc(&d);
            if (PtInRect(&d.DesktopCoordinates, POINT{markX_, markY_})) {
                output = out;
                desk = d.DesktopCoordinates;
                DEVMODEW dm{};
                dm.dmSize = sizeof(dm);
                if (EnumDisplaySettingsW(d.DeviceName, ENUM_CURRENT_SETTINGS, &dm))
                    refreshHz_ = dm.dmDisplayFrequency;
                break;
            }
            out->Release();
        }
        if (!output)
            Release(adapter);
    }
    if (!output) {
        Release(factory);
        return fail("no screen under the window", E_FAIL);
    }
    hr = D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr,
                           &ctx);
    if (SUCCEEDED(hr))
        hr = output->QueryInterface(__uuidof(IDXGIOutput1), reinterpret_cast<void**>(&output1));
    if (SUCCEEDED(hr))
        hr = output1->DuplicateOutput(dev, &dup);
    if (FAILED(hr)) {
        fail("duplicate", hr);
    } else {
        const UINT x = UINT(markX_ - desk.left), y = UINT(markY_ - desk.top);
        quint64 last = 0, full = 0;
        while (!stop_.load()) {
            DXGI_OUTDUPL_FRAME_INFO info{};
            IDXGIResource* res = nullptr;
            hr = dup->AcquireNextFrame(50, &info, &res);
            if (hr == DXGI_ERROR_WAIT_TIMEOUT)
                continue;
            if (FAILED(hr)) {
                fail("frame", hr);
                break;
            }
            if (info.LastPresentTime.QuadPart != 0) {
                ID3D11Texture2D* tex = nullptr;
                res->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&tex));
                if (tex && !staging) {
                    D3D11_TEXTURE2D_DESC td{};
                    tex->GetDesc(&td);
                    td.Width = td.Height = 1;
                    td.MipLevels = td.ArraySize = 1;
                    td.Usage = D3D11_USAGE_STAGING;
                    td.BindFlags = 0;
                    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                    td.MiscFlags = 0;
                    dev->CreateTexture2D(&td, nullptr, &staging);
                }
                if (tex && staging) {
                    const D3D11_BOX box{x, y, 0, x + 1, y + 1, 1};
                    ctx->CopySubresourceRegion(staging, 0, 0, 0, 0, tex, 0, &box);
                    D3D11_MAPPED_SUBRESOURCE map{};
                    if (SUCCEEDED(ctx->Map(staging, 0, D3D11_MAP_READ, 0, &map))) {
                        const uint32_t bgra = *static_cast<const uint32_t*>(map.pData);
                        ctx->Unmap(staging, 0);
                        const int b = int(bgra & 0xFF), g = int((bgra >> 8) & 0xFF), r = int((bgra >> 16) & 0xFF);
                        if (std::abs(r + g - 255) <= 2) {
                            const quint64 low = quint64(b) << 8 | quint64(r);
                            quint64 s = (full & ~quint64(0xFFFF)) | low;
                            if (s + 0x8000 < full)
                                s += 0x10000;
                            full = s;
                            if (s != last) {
                                last = s;
                                QMutexLocker lock(&m_);
                                screen_.push_back({s, int64_t(info.LastPresentTime.QuadPart)});
                            }
                        }
                    }
                }
                Release(tex);
            }
            Release(res);
            dup->ReleaseFrame();
        }
    }
    Release(staging);
    Release(dup);
    Release(output1);
    Release(ctx);
    Release(dev);
    Release(output);
    Release(adapter);
    Release(factory);
}

void LatencyProbe::report()
{
    QMutexLocker lock(&m_);
    QString text;
    auto out = [&](const QString& line) {
        text += line + '\n';
        fprintf(stdout, "%s\n", line.toUtf8().constData());
        fflush(stdout);
    };
    auto first = [](const std::vector<Shown>& v, quint64 serial) -> const Shown* {
        for (const Shown& s : v)
            if (s.serial >= serial)
                return &s;
        return nullptr;
    };
    const double frameMs = 1000.0 / fps_;
    out(QStringLiteral("latency: %1, game frame %2 ms (%3 Hz), screen %4 Hz%5")
            .arg(opt_.set).arg(frameMs, 0, 'f', 2).arg(fps_, 0, 'f', 2).arg(refreshHz_)
            .arg(dupNote_.isEmpty() ? QString() : QStringLiteral(", ") + dupNote_));
    out(QStringLiteral("records: %1 frames (serials %2 to %3), %4 taken by the renderer (%5 to %6), %7 presented, %8 seen on the "
                       "desktop (%9 to %10)")
            .arg(frames_.size()).arg(frames_.empty() ? 0 : frames_.front().serial).arg(frames_.empty() ? 0 : frames_.back().serial)
            .arg(synced_.size()).arg(synced_.empty() ? 0 : synced_.front().serial).arg(synced_.empty() ? 0 : synced_.back().serial)
            .arg(swapped_.size()).arg(screen_.size()).arg(screen_.empty() ? 0 : screen_.front().serial)
            .arg(screen_.empty() ? 0 : screen_.back().serial));
    out(QStringLiteral("press phase  seen  read | lag frames  lag ms | done sync swap screen | total  app"));
    QString csv = QStringLiteral("phase,t0_to_seen,t0_to_read,lag_frames,lag_ms,read_to_done,done_to_sync,sync_to_swap,"
                                 "swap_to_screen,total,app,skipped\n");
    struct Col {
        std::vector<double> seen, read, lagF, lagMs, done, sync, swap, screen, total, app;
    };
    std::map<QString, Col> cols;
    int index = 0;
    for (const Press& p : presses_) {
        index++;
        if (!p.measured)
            continue;
        if (p.frameN < 0 || p.frameE < 0) {
            out(QStringLiteral("%1 %2: %3").arg(index, 3).arg(p.phase, -6)
                    .arg(p.frameN < 0 ? QStringLiteral("never read by a frame") : QStringLiteral("no frame answered it")));
            continue;
        }
        const Shown* sy = first(synced_, p.serialE);
        const Shown* sw = first(swapped_, p.serialE);
        const Shown* sc = first(screen_, p.serialE);
        const double seen = p.seen ? Ms(p.seen - p.t0) : NAN;
        const double read = Ms(p.read - p.t0);
        const double lagF = double(p.frameE - p.frameN);
        const double lagMs = lagF * frameMs;
        const double done = Ms(p.done - p.read) - lagMs;  // the answering frame's own run (its emulation)
        const double sync = sy ? Ms(sy->t - p.done) : NAN;
        const double swap = sy && sw ? Ms(sw->t - sy->t) : NAN;
        const double screen = sw && sc ? Ms(sc->t - sw->t) : NAN;
        const double total = sc ? Ms(sc->t - p.t0) : sw ? Ms(sw->t - p.t0) : NAN;
        const double app = total - lagMs;
        const int skipped = sy ? int(sy->serial - p.serialE) : -1;
        Col& c = cols[p.phase];
        c.seen.push_back(seen);
        c.read.push_back(read);
        c.lagF.push_back(lagF);
        c.lagMs.push_back(lagMs);
        c.done.push_back(done);
        if (sy)
            c.sync.push_back(sync);
        if (sw)
            c.swap.push_back(swap);
        if (sc)
            c.screen.push_back(screen);
        c.total.push_back(total);
        c.app.push_back(app);
        auto f = [](double v) { return std::isnan(v) ? QStringLiteral("  -  ") : QString::number(v, 'f', 1); };
        out(QStringLiteral("%1 %2 %3 %4 | %5 %6 | %7 %8 %9 %10 | %11 %12%13")
                .arg(index, 3).arg(p.phase, -6).arg(f(seen), 5).arg(f(read), 5).arg(lagF, 6).arg(f(lagMs), 7)
                .arg(f(done), 4).arg(f(sync), 4).arg(f(swap), 4).arg(f(screen), 6).arg(f(total), 6).arg(f(app), 5)
                .arg(skipped > 0 ? QStringLiteral("  (%1 frame(s) skipped)").arg(skipped) : QString()));
        csv += QStringLiteral("%1,%2,%3,%4,%5,%6,%7,%8,%9,%10,%11,%12\n")
                   .arg(p.phase).arg(seen).arg(read).arg(lagF).arg(lagMs).arg(done).arg(sync).arg(swap).arg(screen)
                   .arg(total).arg(app).arg(skipped);
    }
    for (const auto& [phase, c] : cols) {
        auto m = [](const std::vector<double>& v) { return QString::number(Median(v), 'f', 1); };
        out(QStringLiteral("median %1 (%2 presses): press to read %3 ms (poll %4), the game's lag %5 frames = %6 ms, "
                           "frame run %7, handed to the renderer %8, render and present %9, present to screen %10; "
                           "total %11 ms, the app's part %12 ms (mean %13)")
                .arg(phase).arg(c.total.size()).arg(m(c.read), m(c.seen), m(c.lagF), m(c.lagMs), m(c.done), m(c.sync),
                                                    m(c.swap), m(c.screen), m(c.total))
                .arg(m(c.app)).arg(Mean(c.app), 0, 'f', 1));
    }
    if (!opt_.out.isEmpty()) {
        QFile f(opt_.out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            f.write(csv.toUtf8());
        QFile t(opt_.out + QStringLiteral(".txt"));
        if (t.open(QIODevice::WriteOnly | QIODevice::Truncate))
            t.write(text.toUtf8());
    }
}
