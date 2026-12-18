#include "TestModes.h"

#include "GameSession.h"
#include "Settings.h"
#include "Training.h"

#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QMap>
#include <QStringList>

#include <algorithm>
#include <cstdio>
#include <map>
#include <vector>

int NetTest(QGuiApplication& app, const QStringList& args)
{
    QMap<QString, QString> kv;
    for (const QString& a : args)
        if (a.contains('='))
            kv[a.section('=', 0, 0)] = a.section('=', 1);
    Settings settings;
    if (kv.contains("roms"))
        settings.overrideRomDir(kv.value("roms"));
    GameSession session(nullptr);
    QObject::connect(&session, &GameSession::ended, &app, [&](const QString& why) {
        fprintf(stdout, "%s\n", qPrintable(why));
        fflush(stdout);
        app.exit(why == QLatin1String("test finished") ? 0 : 1);
    });
    session.playNetTest(kv.value("set", "umk3"), kv.value("side", "1").toInt(), kv.value("port", "7101").toInt(),
                        kv.value("peer", "127.0.0.1:7102"), kv.value("delay", "2").toInt(),
                        kv.value("frames", "3000").toInt(), kv.value("log"), kv.value("join") == QLatin1String("1"),
                        kv.value("seed"), kv.value("shots"));
    const int rc = app.exec();
    session.stop();
    return rc;
}

int TrainingTest(QGuiApplication& app, const QStringList& args)
{
    QMap<QString, QString> kv;
    for (const QString& a : args)
        if (a.contains('='))
            kv[a.section('=', 0, 0)] = a.section('=', 1);
    Settings settings;
    if (kv.contains("roms"))
        settings.overrideRomDir(kv.value("roms"));
    Training training(&settings);
    Training::Test test;
    test.on = true;
    test.frames = kv.value("frames", "6000").toInt();
    test.log = kv.value("log");
    test.shots = kv.value("shots");
    training.setTest(test);
    GameSession session(nullptr);
    // the script's frames run ahead as the player's setting says (runahead= to choose): its log is the same either way
    session.setRunAhead(qBound(0, kv.value("runahead", QString::number(settings.runAhead())).toInt(), Settings::kMaxRunAhead));
    QObject::connect(&session, &GameSession::ended, &app, [&](const QString& why) {
        fprintf(stdout, "%s\n", qPrintable(why));
        fflush(stdout);
        app.exit(why == QLatin1String("test finished") ? 0 : 1);
    });
    session.play(kv.value("set", "umk3"), QStringLiteral("training"));
    const int rc = app.exec();
    session.stop();
    return rc;
}

int RunAheadTest(QGuiApplication& app, const QStringList& args)
{
    Q_UNUSED(app);
    QMap<QString, QString> kv;
    for (const QString& a : args)
        if (a.contains('='))
            kv[a.section('=', 0, 0)] = a.section('=', 1);
    Settings settings;
    if (kv.contains("roms"))
        settings.overrideRomDir(kv.value("roms"));
    Training training(&settings);  // Training's options, as a player has them (the dummy stands)
    const QString set = kv.value("set", "umk3"), mode = kv.value("mode", "arcade");
    const int frames = kv.value("frames", "3000").toInt();
    const bool paced = kv.value("paced", "1") != QLatin1String("0");
    std::vector<int> aheads;
    for (const QString& n : kv.value("ahead", "0,1,2,3").split(','))
        aheads.push_back(qBound(0, n.toInt(), Settings::kMaxRunAhead));
    if (std::find(aheads.begin(), aheads.end(), 0) == aheads.end())
        aheads.insert(aheads.begin(), 0);  // what the others are compared with
    std::sort(aheads.begin(), aheads.end());
    FILE* log = nullptr;
    if (kv.contains("log"))
        log = _wfopen(reinterpret_cast<const wchar_t*>(kv.value("log").utf16()), L"w");
    auto out = [&](const QString& line) {
        fprintf(stdout, "%s\n", qPrintable(line));
        fflush(stdout);
        if (log) {
            fprintf(log, "%s\n", qPrintable(line));
            fflush(log);
        }
    };
    out(QStringLiteral("run-ahead test: %1, %2, %3 frames, %4").arg(set, mode).arg(frames)
            .arg(paced ? QStringLiteral("paced at the board's rate") : QStringLiteral("unpaced")));

    std::map<int, std::shared_ptr<LocalTest::Out>> runs;
    for (int n : aheads) {
        GameSession session(nullptr);
        LocalTest t;
        t.frames = frames;
        t.ahead = n;
        t.paced = paced;
        QEventLoop loop;
        QString why;
        QObject::connect(&session, &GameSession::ended, &loop, [&](const QString& w) {
            why = w;
            loop.quit();
        });
        session.playLocalTest(set, mode, t);
        loop.exec();
        session.stop();
        if (why != QLatin1String("test finished") || int(t.out->frames.size()) < frames) {
            out(QStringLiteral("run-ahead %1: %2").arg(n).arg(why));
            out(QStringLiteral("RESULT FAILED"));
            return 1;
        }
        runs[n] = t.out;
    }

    auto stats = [](std::vector<float> v) {
        std::sort(v.begin(), v.end());
        double sum = 0;
        for (float x : v)
            sum += x;
        auto at = [&](double q) { return v.empty() ? 0.0 : double(v[std::min(v.size() - 1, size_t(q * double(v.size())))]); };
        return QStringLiteral("mean %1 p50 %2 p99 %3 max %4").arg(v.empty() ? 0.0 : sum / double(v.size()), 0, 'f', 2)
            .arg(at(0.5), 0, 'f', 2).arg(at(0.99), 0, 'f', 2).arg(v.empty() ? 0.0 : double(v.back()), 0, 'f', 2);
    };
    const LocalTest::Out& base = *runs[0];
    const double budget = 1000.0 / (base.fps > 1 ? base.fps : 60.0);
    out(QStringLiteral("a frame's time: %1 ms; the state: %2 KB").arg(budget, 0, 'f', 2).arg(base.stateBytes / 1024));
    bool ok = true;
    for (int n : aheads) {
        const LocalTest::Out& r = *runs[n];
        std::vector<float> work, real, save, ahead, load;
        int late = 0;
        for (const LocalTest::Frame& f : r.frames) {
            work.push_back(f.work);
            real.push_back(f.real);
            if (n > 0) {
                save.push_back(f.save);
                ahead.push_back(f.ahead / float(n));
                load.push_back(f.load);
            }
            late += f.late ? 1 : 0;
        }
        out(QStringLiteral("run-ahead %1: a tick %2 ms (%3% of a frame at p99), late %4").arg(n).arg(stats(work))
                .arg(100.0 * [&] { auto w = work; std::sort(w.begin(), w.end());
                                   return double(w[std::min(w.size() - 1, size_t(0.99 * double(w.size())))]); }() / budget,
                     0, 'f', 0)
                .arg(late));
        out(QStringLiteral("    the real frame %1").arg(stats(real)));
        {  // where the slowest ticks were (a stall of the PC's or of the game's own work)
            std::vector<std::pair<float, size_t>> slow;
            for (size_t i = 0; i < r.frames.size(); i++)
                slow.push_back({r.frames[i].work, i});
            std::partial_sort(slow.begin(), slow.begin() + std::min<size_t>(5, slow.size()), slow.end(),
                              [](const auto& a, const auto& b) { return a.first > b.first; });
            QString list;
            for (size_t k = 0; k < 5 && k < slow.size(); k++)
                list += QStringLiteral(" %1 ms at %2;").arg(slow[k].first, 0, 'f', 1).arg(slow[k].second);
            out(QStringLiteral("    slowest ticks:") + list);
        }
        if (n == 0)
            continue;
        out(QStringLiteral("    save %1; a frame run ahead %2; load %3").arg(stats(save), stats(ahead), stats(load)));
        // the real game: the same sound every frame and the same state at every checkpoint as without run-ahead
        int soundDiff = 0, padDiff = 0;
        for (size_t i = 0; i < r.frames.size() && i < base.frames.size(); i++) {
            soundDiff += r.frames[i].audio != base.frames[i].audio ? 1 : 0;
            padDiff += (r.frames[i].p1 != base.frames[i].p1 || r.frames[i].p2 != base.frames[i].p2) ? 1 : 0;
        }
        const bool sameStates = r.states == base.states;
        // the picture: tick i shows frame i + n; where the inputs stayed the same over those frames it must be the
        // very picture the real frame i + n had without run-ahead (else a frame would flicker)
        int steady = 0, steadyDiff = 0, changed = 0, changedDiff = 0;
        for (size_t i = 0; i + size_t(n) < base.frames.size() && i < r.frames.size(); i++) {
            bool same = true;
            for (int k = 1; k <= n; k++)
                same = same && base.frames[i + size_t(k)].p1 == base.frames[i].p1 &&
                       base.frames[i + size_t(k)].p2 == base.frames[i].p2;
            const bool match = r.frames[i].shown == base.frames[i + size_t(n)].shown;
            if (same) {
                steady++;
                steadyDiff += match ? 0 : 1;
            } else {
                changed++;
                changedDiff += match ? 0 : 1;
            }
        }
        out(QStringLiteral("    sound: %1 of %2 frames differ; inputs: %3 differ; states: %4 of %5 checkpoints %6")
                .arg(soundDiff).arg(r.frames.size()).arg(padDiff).arg(r.states.size()).arg(base.states.size())
                .arg(sameStates ? QStringLiteral("the same") : QStringLiteral("DIFFERENT")));
        out(QStringLiteral("    picture: %1 ticks with steady inputs, %2 not the frame %3 on; %4 with a change, %5 of "
                           "them predicted otherwise")
                .arg(steady).arg(steadyDiff).arg(n).arg(changed).arg(changedDiff));
        if (soundDiff || padDiff || !sameStates || steadyDiff)
            ok = false;
    }
    out(ok ? QStringLiteral("RESULT ok") : QStringLiteral("RESULT FAILED"));
    if (log)
        fclose(log);
    return ok ? 0 : 1;
}
