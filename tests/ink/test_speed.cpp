// Limits apply to optimised builds; the lowest of several runs counts, because other programs may be busy.
#include "InkTest.h"
using namespace inktest;

class T : public QObject {
    Q_OBJECT
    ink::Geometry g;
    template <class F> static double best(int runs, F f) {              // ms
        double b = INFINITY;
        for (int i = 0; i < runs; ++i) { QElapsedTimer t; t.start(); f(); b = std::min(b, double(t.nsecsElapsed()) * 1e-6); }
        return b;
    }
private slots:
    void addingAPoint() {
        for (Texture t : {Texture::Pen, Texture::Ink}) for (double zoom : {1.0, 10.0}) for (int rate : {200, 1000}) {
            constexpr int Count = 6000, Group = 100;
            std::vector<double> least(Count / Group, INFINITY);
            for (int run = 0; run < 5; ++run) {
                ink::StrokeBuilder b;
                b.begin(pen(t, 30), zoom);
                for (int k = 0; k < Count / Group; ++k) {
                    QElapsedTimer timer; timer.start();
                    for (int i = 0; i < Group; ++i) { const int n = k * Group + i; b.add({cursive(double(n) / rate) / zoom, 0.5 + 0.3 * std::sin(n * 0.05), true, qint64(n) * 1000000 / rate}); }
                    least[size_t(k)] = std::min(least[size_t(k)], double(timer.nsecsElapsed()) * 1e-6 / Group);
                }
            }
            const double most = *std::max_element(least.begin(), least.end());
            qInfo("texture %d, zoom %g, %d per second: %.4f ms per point at most", int(t), zoom, rate, most);
            QVERIFY(most < 0.2);
        }
    }
    void finishing() {
        double b = INFINITY; qsizetype n = 0;
        for (int run = 0; run < 3; ++run) {
            ink::StrokeBuilder s;
            s.begin(pen(Texture::Pen, 3), 1);
            for (int i = 0; i < 6000; ++i) s.add({cursive(i * 0.005), 0.5 + 0.3 * std::sin(i * 0.05), true, i * 5000});
            QElapsedTimer t; t.start();
            n = s.finish()->as<StrokeData>()->points.size();
            b = std::min(b, double(t.nsecsElapsed()) * 1e-6);
        }
        qInfo("finishing 30 seconds of writing: %.2f ms, %lld points", b, qint64(n));
        QVERIFY(b < 30);
    }
    void eraserStep() {
        // 200 strokes on a screen, written closely (letters touch each other), and one move of the eraser through them.
        QVector<ObjectPtr> objects;
        for (int i = 0; i < 200; ++i) objects << moved(written(Texture::Pen, 3, 0.4, quint32(i + 1)), {(i % 20) * 32.0, (i / 20) * 40.0});
        int touched = 0;
        const auto step = [&](const QVector<QPointF>& path, double r) {
            touched = 0;
            for (const auto& o : objects) touched += g.erase(o, path, r).has_value();
        };
        const double normal = best(30, [&] { step({{300, 200}, {330, 212}}, 20); });
        qInfo("eraser of 40 px, 32 px further: %.2f ms, %d of 200 strokes touched", normal, touched);
        QVERIFY(touched > 0);
        QVERIFY(normal < 4);
        // Zoomed out to 5 %: the eraser covers a large part of the page.
        const double far = best(30, [&] { step({{200, 200}, {500, 260}}, 400); });
        qInfo("eraser of 40 px at 5 %% zoom: %.2f ms, %d of 200 strokes touched", far, touched);
        QVERIFY(touched > 100);
        QVERIFY(far < 4);
        // The worst case: 200 strokes on top of each other, all touched. Then the pieces that are left.
        for (auto& o : objects) o = moved(o, -o->origin);
        const double all = best(15, [&] { step({{0, 0}, {30, 12}}, 8); });
        qInfo("all %d strokes touched: %.2f ms", touched, all);
        QCOMPARE(touched, 200);
        QVERIFY(all < 40);
        QVector<ObjectPtr> pieces;
        for (const auto& o : objects) pieces += *g.erase(o, {{0, 0}, {30, 12}}, 8);
        int again = 0;
        const double next = best(15, [&] { again = 0; for (const auto& o : pieces) again += g.erase(o, {{30, 12}, {34, 20}}, 8).has_value(); });
        qInfo("next move: %d of %lld pieces touched, %.2f ms", again, qint64(pieces.size()), next);
    }
    void outlines() {
        for (const auto& o : {written(Texture::Pen, 3, 0.4), wbtest::handwriting(1).objects[0]}) {
            const auto& s = *o->as<StrokeData>();
            const auto r = g.ribbon(s, 0.015);
            const auto q = ink::parts(r, 0.015);
            size_t n = 0; for (const auto& x : q) n += x.size();
            qInfo("%lld stored points, %lld ribbon points, %zu parts with %zu corners; ribbon %.4f ms, union %.4f ms", qint64(s.points.size()), qint64(r.points.size()), q.size(), n,
                  best(50, [&] { g.ribbon(s, 0.015); }), best(50, [&] { g.outline(*o, 0.03); }));
        }
        const auto v = wbtest::handwriting(1000).objects;
        const double t = best(5, [&] { for (const auto& o : v) g.outline(*o, 0.05); });
        const auto pencil = written(Texture::Pencil, 3, 0.6);
        const double p = best(5, [&] { g.grainOutline(*pencil, 100000); });
        qInfo("outline of a stroke: %.3f ms, with grain: %.2f ms", t / 1000, p);
        QVERIFY(t < 500);
    }
};
WB_TEST_MAIN(T)
#include "test_speed.moc"
