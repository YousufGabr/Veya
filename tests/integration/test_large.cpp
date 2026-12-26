// A board with 10,000 strokes, 100 images and 50 PDF pages in the complete app, and the figures of the plan.
// Run it alone; beside other programs the times mean nothing.
#include "Whole.h"
#include <QBuffer>
#include <QElapsedTimer>
#include <QSignalSpy>
#include <algorithm>
#include <numeric>
#include <windows.h>
#include <psapi.h>
using namespace wb;
using namespace wbtest;

class T : public QObject {
    Q_OBJECT
    static double megabytes() {
        PROCESS_MEMORY_COUNTERS_EX m{};
        GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof m);
        return double(m.PrivateUsage) / 1e6;
    }
    static double processorSeconds() {
        FILETIME c, e, k, u;
        GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u);
        const auto s = [](FILETIME f) { return double((quint64(f.dwHighDateTime) << 32) | f.dwLowDateTime) * 1e-7; };
        return s(k) + s(u);
    }
    // Frames drawn and processor use while nothing happens.
    static std::pair<int, double> idle(Whole& w) {
        QTest::qWait(1500);
        std::atomic<int> frames{0};
        const auto c = connect(w.window, &QQuickWindow::frameSwapped, w.window, [&] { ++frames; }, Qt::DirectConnection);
        const double before = processorSeconds();
        QTest::qWait(3000);
        const double used = (processorSeconds() - before) / 3 * 100;
        disconnect(c);
        return {frames.load(), used};
    }
private slots:
    void emptyBoard() {
        Modules::clear();
        QTemporaryDir dir;
        Whole w(dir.filePath("Boards"));
        w.app->createBoard();
        QTRY_VERIFY(w.isOpen() && !w.app->loading());
        const auto [frames, used] = idle(w);
        qInfo("empty board: %.0f MB; idle: %d frames in 3 s, %.1f %% of one core", megabytes(), frames, used);
        QCOMPARE(frames, 0);
        QVERIFY(used < 3);
        QVERIFY(megabytes() < 200);
    }
    void largeBoard() {
        Modules::clear();
        QTemporaryDir dir;
        Whole w(dir.filePath("Boards"));
        AssetMap assets;
        BoardSnapshot b = handwriting(10000);
        b.pens = w.services->settings->penPresets().first().pens;
        QRectF all;
        for (const auto& o : b.objects) all |= worldBounds(*o);
        QByteArray z = b.objects.last()->z;
        const auto add = [&](ObjectPtr p, QPointF at) {
            Object o = *p;
            o.origin = at;
            o.z = z = Document::zBetween(z, {});
            b.objects << std::make_shared<const Object>(std::move(o));
        };
        QRandomGenerator r(1);
        for (int i = 0; i < 100; ++i) {                     // each one different, like photos
            QImage photo(1600, 1000, QImage::Format_RGB32);
            for (int y = 0; y < 1000; ++y) for (int x = 0; x < 1600; ++x) photo.setPixel(x, y, qRgb((x + i * 13) & 255, (y * 2 + i) & 255, ((x ^ y) + i * 7) & 255));
            QByteArray jpg;
            QBuffer f(&jpg);
            f.open(QIODevice::WriteOnly);
            photo.save(&f, "JPG", 85);
            const AssetHash h = QCryptographicHash::hash(jpg, QCryptographicHash::Sha256);
            assets.insert(h, {jpg, QStringLiteral("image/jpeg")});
            Object o = *image({}, assets, {1600, 1000}, 0xff000000u | uint(i));
            auto d = *o.as<ImageData>();
            d.asset = h;
            o.data = d;
            add(std::make_shared<const Object>(o), {all.right() + 1000 + (i % 10) * 1700.0, (i / 10) * 1100.0});
        }
        const QByteArray pdf = samplePdf(50);
        const Object page = *pdfPage({}, assets);
        const AssetHash h = QCryptographicHash::hash(pdf, QCryptographicHash::Sha256);
        assets.insert(h, {pdf, QStringLiteral("application/pdf")});
        for (int i = 0; i < 50; ++i) {
            Object o = page;
            auto d = *o.as<PdfPageData>();
            d.asset = h;
            d.page = i;
            o.id = newId();
            o.data = d;
            add(std::make_shared<const Object>(o), {(i % 10) * 900.0, all.bottom() + 1000 + (i / 10) * 1200.0});
        }
        const auto id = w.services->library->add(b, assets);
        QVERIFY2(id, qPrintable(id.error));
        assets.clear();

        // ---- opening
        QElapsedTimer t;
        t.start();
        w.app->openBoard(id.value->toString());
        QVERIFY(QTest::qWaitFor([&] { return w.isOpen() && !w.app->loading(); }, 10000));
        const qint64 opened = t.elapsed();
        QCOMPARE(w.doc().count(), 10150);
        w.canvas().fitContent(false);
        const QImage whole = w.settled();
        whole.save(QStringLiteral("large.png"));
        const double shown = megabytes();
        QVERIFY(opened < 1000);

        // ---- moving over all of it, at different scales
        QVector<qint64> times;
        QElapsedTimer clock;
        clock.start();
        const auto c = connect(w.window, &QQuickWindow::frameSwapped, w.window, [&] { times << clock.nsecsElapsed(); }, Qt::DirectConnection);
        for (double zoom : {0.05, 0.3, 1.0}) {
            times.clear();
            QElapsedTimer run;
            run.start();
            for (int i = 0; i < 300; ++i) {
                const double f = i / 300.0;
                w.canvas().setView({{f * (all.right() + 10000), all.height() * (0.2 + f)}, zoom}, false);
                w.window->requestUpdate();
                const qsizetype n = times.size();
                while (times.size() == n && run.elapsed() < 30000) QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 5);
            }
            QVector<double> gaps;
            for (qsizetype i = 1; i < times.size(); ++i) gaps << (times[i] - times[i - 1]) * 1e-6;
            std::sort(gaps.begin(), gaps.end());
            const double fps = 1000.0 * double(gaps.size()) / std::accumulate(gaps.begin(), gaps.end(), 0.0);
            qInfo("moving at %.0f %%: %.0f frames per second, 99 %% under %.1f ms, longest %.1f ms", zoom * 100, fps, gaps[gaps.size() * 99 / 100], gaps.last());
            QVERIFY(fps > 120);
        }

        // ---- writing on it: from the pen's event to the frame that shows it
        disconnect(c);
        w.canvas().setView({{500, 500}, 1}, false);
        w.settled();
        TabletSim pen(w.window);
        pen.proximity(true);
        QVector<double> delays;
        pen.press({500, 300});
        for (int i = 1; i <= 200; ++i) {
            QSignalSpy swapped(w.window, &QQuickWindow::frameSwapped);
            QElapsedTimer e;
            e.start();
            pen.move({500 + i * 1.5, 300 + 60 * std::sin(i * 0.1)}, 0.5);
            while (swapped.isEmpty() && e.elapsed() < 500) QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 5);
            delays << e.nsecsElapsed() * 1e-6;
        }
        pen.release({800, 300});
        pen.proximity(false);
        QCOMPARE(w.doc().count(), 10151);
        std::sort(delays.begin(), delays.end());
        const auto [frames, used] = idle(w);
        qInfo("open after %lld ms, %.0f MB when all of it shows; pen to frame: median %.1f ms, 99 %% under %.1f ms; idle: %d frames, %.1f %% of one core; %.0f MB in the end",
              opened, shown, delays[100], delays[197], frames, used, megabytes());
        QVERIFY(delays[100] < 8);
        QCOMPARE(frames, 0);
        const auto now = contents(w.doc());
        w.app->showHome();
        QTRY_VERIFY(!w.isOpen());
        QVERIFY(w.open(*id.value));
        QCOMPARE(contents(w.doc()), now);
    }
};
WB_TEST_MAIN(T)
#include "test_large.moc"
