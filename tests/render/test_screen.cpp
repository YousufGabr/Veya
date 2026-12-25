// The real thing: a visible window, synchronized with the screen like the app. Keeps the screen for a few seconds.
#include "RenderBoard.h"
#include <QTimer>
#include <algorithm>
#include <numeric>
using namespace wb;
class T : public QObject {
    Q_OBJECT
private slots:
    void panAndZoom() {
        wbtest::TestBoard b(wbtest::handwriting(10000), {}, {1600, 900}, false);
        b.view.raise();
        const double rate = b.view.screen()->refreshRate();
        for (bool zoom : {false, true}) {
            const auto at = [&](double t) { return zoom ? Viewport{{4200, 1500}, std::exp2(-1 - std::cos(t * 2) * 3.3)} : Viewport{{4200 + std::sin(t) * 2500, 1500 + std::cos(t * 1.7) * 900}, 0.5}; };
            b.canvas->setView(at(0), false);
            wbtest::finished(b);
            QVector<double> times;
            QElapsedTimer clock, whole;
            whole.start(); clock.start();
            QEventLoop loop;
            const auto link = connect(&b.view, &QQuickWindow::frameSwapped, this, [&] {
                times << double(clock.nsecsElapsed()) / 1e6;
                clock.restart();
                if (whole.elapsed() > 3000) { loop.quit(); return; }
                b.canvas->setView(at(double(whole.nsecsElapsed()) / 1e9), false);
            }, Qt::QueuedConnection);
            b.canvas->setView(at(0.01), false);
            QTimer::singleShot(8000, &loop, &QEventLoop::quit);
            loop.exec();
            disconnect(link);
            QVERIFY(times.size() > 20);
            const double fps = 1000 * double(times.size()) / std::accumulate(times.begin(), times.end(), 0.0);
            std::sort(times.begin(), times.end());
            qInfo("%s, screen with %.0f Hz: %.0f frames per second, 99 %% under %.2f ms, slowest %.2f ms", zoom ? "zoom" : "pan", rate, fps, times[times.size() * 99 / 100], times.last());
            QVERIFY(fps >= std::min(120.0, rate * 0.95));
        }
    }
};
WB_TEST_MAIN(T)
#include "test_screen.moc"
