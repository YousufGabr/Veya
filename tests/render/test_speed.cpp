// Speed. The numbers that count are those of a Release build on an otherwise quiet computer.
#include "RenderBoard.h"
#include <QTimer>
#include <rhi/qrhi.h>
#include <windows.h>
#include <timeapi.h>
#include <algorithm>
#include <numeric>
using namespace wb;
static const bool noVsync = qputenv("QSG_NO_VSYNC", "1") && qputenv("QSG_RHI_PROFILE", "1");   // the second one measures the graphics card
class T : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QVERIFY(noVsync);
        // Qt starts frames with a timer. For windows that cannot be seen, like this one, Windows makes timers coarse (16 ms) from time
        // to time, which slowed down an empty board in the same way. test_screen measures with a visible window.
        PROCESS_POWER_THROTTLING_STATE s{PROCESS_POWER_THROTTLING_CURRENT_VERSION, PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION, 0};
        SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &s, sizeof s);
        timeBeginPeriod(1);
    }
    void tenThousandStrokes_data() {
        QTest::addColumn<int>("strokes");
        QTest::newRow("empty board, for comparison") << 0;
        QTest::newRow("10,000 strokes") << 10000;
    }
    void tenThousandStrokes() {
        QFETCH(int, strokes);
        wbtest::TestBoard b(strokes ? wbtest::handwriting(strokes) : BoardSnapshot(), {}, {1920, 1080});
        const QPointF middle(4200, 1500);
        struct Case { const char* name; std::function<Viewport(double)> at; };
        const Case cases[] = {
            {"pan, everything visible", [&](double t) { return Viewport{middle + QPointF(std::sin(t * 2) * 600, std::cos(t) * 300), 0.22}; }},
            {"pan at 60 %", [&](double t) { return Viewport{middle + QPointF(std::sin(t) * 2500, std::cos(t * 1.7) * 900), 0.6}; }},
            {"pan at 100 %", [&](double t) { return Viewport{middle + QPointF(std::sin(t) * 3000, std::cos(t * 1.7) * 1000), 1}; }},
            {"zoom from 5 % to 1000 % and back", [&](double t) { return Viewport{middle, std::exp2(-1 + std::cos(t * 2) * -3.3 + 0.0)}; }}};
        for (const auto& c : cases) {
            b.canvas->setView(c.at(0), false);
            wbtest::finished(b);
            QVector<double> times;
            // Where the time goes: our own work, and waiting for Windows to accept the picture.
            QElapsedTimer stage;
            stage.start();
            std::atomic<qint64> synced = 0, rendered = 0;
            std::atomic<qint64> asked = 0;
            QVector<double> work, present, wait, card; // render thread
            const auto a = connect(&b.view, &QQuickWindow::beforeSynchronizing, &b.view, [&] { synced = stage.nsecsElapsed(); wait << double(synced - asked) / 1e6; }, Qt::DirectConnection);
            const auto r = connect(&b.view, &QQuickWindow::afterRendering, &b.view, [&] { rendered = stage.nsecsElapsed(); work << double(rendered - synced) / 1e6;
                if (b.view.swapChain()) if (const double g = b.view.swapChain()->currentFrameCommandBuffer()->lastCompletedGpuTime(); g > 0) card << g * 1000; }, Qt::DirectConnection);
            const auto w = connect(&b.view, &QQuickWindow::frameSwapped, &b.view, [&] { present << double(stage.nsecsElapsed() - rendered) / 1e6; }, Qt::DirectConnection);
            QVector<double> polish;
            QElapsedTimer clock, whole;
            whole.start();
            clock.start();
            bool more = true;
            QEventLoop loop;
            const auto next = [&] {
                times << double(clock.nsecsElapsed()) / 1e6;
                clock.restart();
                if (whole.elapsed() > 4000) { more = false; loop.quit(); return; }
                b.canvas->setView(c.at(double(whole.nsecsElapsed()) / 1e9), false);
                QElapsedTimer p;
                p.start();
                b.canvas->item()->ensurePolished();
                polish << double(p.nsecsElapsed()) / 1e6;
                asked = stage.nsecsElapsed();
            };
            const auto link = connect(&b.view, &QQuickWindow::frameSwapped, this, next, Qt::QueuedConnection);
            b.canvas->setView(c.at(0.01), false);
            QTimer::singleShot(10000, &loop, &QEventLoop::quit);
            loop.exec();
            disconnect(link);
            QTest::qWait(100);                           // the render thread is done with the lists
            disconnect(a); disconnect(r); disconnect(w);
            const auto show = [&](const char* name, QVector<double> v) {
                if (v.isEmpty()) return;
                std::sort(v.begin(), v.end());
                qInfo("    %-34s median %.2f ms, 99 %% under %.2f, slowest %.2f", name, v[v.size() / 2], v[v.size() * 99 / 100], v.last());
            };
            show("main thread", polish); show("render thread", work); show("handing the picture to Windows", present); show("graphics card", card); show("waiting until Qt starts the frame", wait);
            QVERIFY(times.size() > 20);
            const double average = std::accumulate(times.begin(), times.end(), 0.0) / times.size();
            std::sort(times.begin(), times.end());
            qInfo("%s: %.0f frames per second, 99 %% of the frames under %.2f ms, slowest %.2f ms", c.name, 1000 / average, times[times.size() * 99 / 100], times.last());
            QVERIFY2(1000 / average >= 120, c.name);
#ifdef NDEBUG
            // The canvas's own work for one frame. Other programs can interrupt it, so the slowest tenth is only printed.
            std::sort(polish.begin(), polish.end());
            std::sort(work.begin(), work.end());
            QVERIFY2(polish[polish.size() * 9 / 10] + work[work.size() * 9 / 10] <= 1000.0 / 120 / 4, c.name);
#endif
        }
    }
    void longLiveStroke() {
        wbtest::TestBoard b({}, {}, {1920, 1080});
        for (Texture t : {Texture::Pen, Texture::Pencil}) {
            LiveInk l;
            l.origin = {-900, 0};
            l.stroke = {t, 0xff000000, 4, {}};
            QVector<double> early, late;
            for (int i = 0; i < 5000; ++i) {
                l.stroke.points << InkPoint{float(i * 0.35), float(std::sin(i * 0.03) * 200), float(0.5 + 0.3 * std::sin(i * 0.01))};
                l.stablePoints = std::max(0, i - 4);
                QElapsedTimer c;
                c.start();
                b.canvas->setLive(&l);
                b.canvas->item()->ensurePolished();      // everything the main thread does for one event
                const double ms = double(c.nsecsElapsed()) / 1e6;
                if (i >= 500 && i < 1000) early << ms;
                if (i >= 4500) late << ms;
                if (i % 8 == 0) QCoreApplication::processEvents();
            }
            std::sort(early.begin(), early.end());
            std::sort(late.begin(), late.end());
            qInfo("live stroke: %.3f ms at 500 to 1000 points, %.3f ms at 4500 to 5000, 99 %% under %.3f, slowest %.3f", early[250], late[250], late[495], late.last());
            QVERIFY(late[495] < 1);
            QVERIFY(late[250] < early[250] * 3 + 0.05);
            b.canvas->setLive(nullptr);
        }
    }
    void finishingAStrokeOnAFullBoard() {
        wbtest::TestBoard b(wbtest::handwriting(10000), {}, {1920, 1080});
        b.canvas->setView({{4000, 1500}, 1}, false);
        wbtest::finished(b);
        QVector<double> main, ready;
        for (int i = 0; i < 100; ++i) {
            QElapsedTimer c;
            c.start();
            b.doc().apply({{}, {{nullptr, wbtest::stroke({3900.0 + i, 1500}, {4100, 1600.0 + i})}}, {}, {}});
            b.canvas->item()->ensurePolished();
            main << double(c.nsecsElapsed()) / 1e6;
            while (!wbtest::real(b).settled()) QCoreApplication::processEvents();
            ready << double(c.nsecsElapsed()) / 1e6;
        }
        std::sort(main.begin(), main.end());
        std::sort(ready.begin(), ready.end());
        qInfo("finishing a stroke: %.2f ms on the main thread, replaced after %.1f ms, slowest %.1f ms", main[50], ready[50], ready.last());
        QVERIFY(main[50] < 2);
        QVERIFY(ready[50] < 50);
    }
    void opening() {
        const auto s = wbtest::handwriting(10000);
        wbtest::TestBoard b({}, {}, {1920, 1080});
        const auto big = b.modules.board(s);
        const auto old = b.session;
        QElapsedTimer c;
        c.start();
        b.canvas->setSession(big.get());
        b.canvas->fitContent(false);
        b.grab();
        const double first = double(c.nsecsElapsed()) / 1e6;
        wbtest::finished(b);
        qInfo("opening 10,000 strokes: first frame after %.0f ms, complete after %lld ms, meshes %.1f MB", first, c.elapsed(), double(wbtest::real(b).meshBytes()) / (1 << 20));
        QVERIFY(c.elapsed() < 3000);
        b.canvas->setSession(old.get());
    }
};
WB_TEST_MAIN(T)
#include "test_speed.moc"
