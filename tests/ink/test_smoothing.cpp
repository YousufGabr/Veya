#include "InkTest.h"
using namespace inktest;

class T : public QObject {
    Q_OBJECT
    // Root mean square distance from the line through (0,0) with the given direction, without the ends.
    static double jitter(const QVector<QPointF>& v, QPointF dir) {
        double s = 0; int n = 0;
        for (qsizetype i = 0; i < v.size(); ++i) {
            const double along = QPointF::dotProduct(v[i], dir);
            if (along < 30 || along > 370) continue;
            const double e = v[i].x() * dir.y() - v[i].y() * dir.x();
            s += e * e; ++n;
        }
        return std::sqrt(s / std::max(1, n));
    }
    static QVector<QPointF> centre(const ObjectPtr& o) {
        QVector<QPointF> out;
        const auto r = ink::Geometry().ribbon(*o->as<StrokeData>(), 0.05);
        for (qsizetype i = 1; i < r.points.size(); ++i) {          // evenly spaced, not by stored points
            const QPointF a = r.points[i - 1].center, b = r.points[i].center;
            const int n = 1 + int(QLineF(a, b).length());
            for (int k = 0; k < n; ++k) out << a + (b - a) * (double(k) / n) + o->origin;
        }
        return out;
    }
private slots:
    void jitterIsReduced_data() {
        QTest::addColumn<double>("speed"); QTest::addColumn<double>("noise"); QTest::addColumn<double>("zoom"); QTest::addColumn<int>("rate");
        QTest::newRow("slow") << 60.0 << 0.5 << 1.0 << 200;
        QTest::newRow("normal") << 400.0 << 0.5 << 1.0 << 200;
        QTest::newRow("normal, less noise") << 400.0 << 0.25 << 1.0 << 200;
        QTest::newRow("normal, zoomed in") << 400.0 << 0.5 << 6.0 << 200;
        QTest::newRow("normal, zoomed out") << 400.0 << 0.5 << 0.2 << 200;
        QTest::newRow("1000 events per second") << 400.0 << 0.5 << 1.0 << 1000;
    }
    void jitterIsReduced() {
        QFETCH(double, speed); QFETCH(double, noise); QFETCH(double, zoom); QFETCH(int, rate);
        const QPointF dir(std::cos(0.4), std::sin(0.4));
        double before = 0, after = 0;
        for (quint32 seed = 1; seed <= 12; ++seed) {
            Rng r(seed);
            ink::StrokeBuilder b;
            b.begin(pen(Texture::Pen, 3), zoom);
            QVector<QPointF> raw;
            for (int i = 0; double(i) / rate * speed <= 400; ++i) {
                const QPointF p = dir * (double(i) / rate * speed) + QPointF(r.normal(), r.normal()) * noise;
                raw << p;
                b.add({p / zoom, 0.5, true, qint64(i) * 1000000 / rate});
            }
            auto line = centre(b.finish());
            for (auto& p : line) p *= zoom;
            before += jitter(raw, dir); after += jitter(line, dir);
        }
        qInfo("jitter %.3f px -> %.3f px, %.0f%% less", before / 12, after / 12, 100 * (1 - after / before));
        QVERIFY(after <= 0.3 * before);
    }
    void lagIsSmall() {
        for (double speed : {250.0, 400.0, 800.0, 2000.0}) {
            ink::StrokeBuilder b;
            b.begin(pen(Texture::Pen, 3), 1);
            double worst = 0;
            for (int i = 0; i <= 200; ++i) {
                const double x = speed * i * 0.005;
                b.add({{x, 0}, 0.5, true, i * 5000});
                if (i < 20) continue;
                const auto& l = b.live();
                worst = std::max(worst, x - (l.origin.x() + double(l.stroke.points[l.stroke.points.size() - 1 - l.predictedPoints].x)));
            }
            const double shown = b.live().origin.x() + double(b.live().stroke.points.last().x) - speed;
            qInfo("%4.0f px/s: tip %.2f ms behind the pen without prediction, %.1f ms ahead with it", speed, worst / speed * 1000, shown / speed * 1000);
            QVERIFY(worst / speed < 0.008);
            QVERIFY(shown > 0 && shown <= speed * 0.02 + 1);
        }
    }
    void filterAloneLagsLittle() {   // the settled part must not trail either: the shape has to stay the same
        ink::StrokeBuilder b;
        b.begin(pen(Texture::Pen, 3), 1);
        for (int i = 0; i <= 400; ++i) b.add({cursive(i * 0.005), 0.5, true, i * 5000});
        const auto line = centre(b.finish());
        double worst = 0, sum = 0; int n = 0;
        for (double t = 0; t <= 2; t += 0.003) {
            const QPointF p = cursive(t);
            double best = INFINITY;
            for (qsizetype i = 1; i < line.size(); ++i) best = std::min(best, ink::distance(p, line[i - 1], line[i]));
            worst = std::max(worst, best); sum += best; ++n;
        }
        qInfo("letters of 32 px: shape changes by %.2f px on average, %.2f px at most", sum / n, worst);
        QVERIFY(worst < 2.0);
        QVERIFY(sum / n < 1.0);
    }
    void finishedPartsNeverChange() {
        for (Texture t : {Texture::Pen, Texture::Ink, Texture::Pencil, Texture::Highlighter}) for (double zoom : {0.1, 1.0, 10.0}) {
            ink::StrokeBuilder b;
            Rng r(7);
            b.begin(pen(t, 6), zoom);
            QVector<InkPoint> old;
            int most = 0;
            for (int i = 0; i < 600; ++i) {
                b.add({(cursive(i * 0.005) + QPointF(r.normal(), r.normal()) * 0.3) / zoom, r.u(0.3, 0.7), true, i * 5000});
                const auto& l = b.live();
                QVERIFY(l.stablePoints >= old.size() && l.stablePoints + l.predictedPoints <= l.stroke.points.size());
                QVERIFY(std::equal(old.begin(), old.end(), l.stroke.points.begin()));
                old = l.stroke.points.first(l.stablePoints);
                most = std::max(most, int(l.stroke.points.size()) - l.stablePoints);
            }
            QVERIFY(old.size() > 200);
            if (zoom == 1.0) qInfo("texture %d: at most %d points can still change", int(t), most);
        }
    }
    void finishingDoesNotJump() {
        for (Texture t : {Texture::Pen, Texture::Ink, Texture::Pencil, Texture::Highlighter}) for (double zoom : {0.2, 1.0, 5.0}) {
            ink::StrokeBuilder b;
            b.begin(pen(t, 6), zoom);
            for (int i = 0; i < 300; ++i) b.add({cursive(i * 0.005) / zoom, 0.5 + 0.3 * std::sin(i * 0.05), true, i * 5000});
            for (int i = 0; i < 3; ++i) b.add({cursive(299 * 0.005) / zoom, 0.5, true, (300 + i) * 5000 + 100000});   // stands still
            const LiveInk l = b.live();
            QCOMPARE(l.predictedPoints, 0);
            const auto o = b.finish();
            const auto& s = *o->as<StrokeData>();
            QVERIFY(s.points.size() < l.stroke.points.size());
            const auto line = ink::Geometry().ribbon(s, 0.02 / zoom);
            for (const auto& p : l.stroke.points) {
                double best = INFINITY, width = 0;
                for (qsizetype i = 1; i < line.points.size(); ++i) {
                    const auto &u = line.points[i - 1], &v = line.points[i];
                    const double d = ink::distance(l.origin + QPointF(p.x, p.y) - o->origin, u.center, v.center);
                    if (d < best) { best = d; width = std::min(std::abs(double(u.halfWidth) - 3 * ink::widthFactor(t, p.pressure)), std::abs(double(v.halfWidth) - 3 * ink::widthFactor(t, p.pressure))); }
                }
                QVERIFY2(best * zoom < 0.13, qPrintable(QString::number(best * zoom)));
                QVERIFY2(width * zoom < 0.5, qPrintable(QString::number(width * zoom)));
            }
        }
    }
    void sameFeelAtEveryZoom() {
        const auto draw = [](double zoom) {
            ink::StrokeBuilder b;
            b.begin(pen(Texture::Pen, float(4 / zoom)), zoom);
            for (int i = 0; i < 200; ++i) b.add({cursive(i * 0.005) / zoom, 0.5, true, i * 5000});
            return b.finish();
        };
        const auto a = draw(1), c = draw(8);
        QCOMPARE(a->as<StrokeData>()->points.size(), c->as<StrokeData>()->points.size());
        for (qsizetype i = 0; i < a->as<StrokeData>()->points.size(); ++i)
            QVERIFY(std::abs(a->as<StrokeData>()->points[i].x - 8 * c->as<StrokeData>()->points[i].x) < 0.01f);
    }
    void prediction() {
        ink::StrokeBuilder b;
        b.begin(pen(Texture::Pen, 3), 1);
        double x = 0;
        for (int i = 0; i < 60; ++i) b.add({{x += 4, 0}, 0.5, true, i * 5000});
        QVERIFY(b.live().predictedPoints > 0);
        for (int i = 60; i < 64; ++i) b.add({{x += 0.8, 0}, 0.5, true, i * 5000});       // brakes
        QCOMPARE(b.live().predictedPoints, 0);
        const auto o = b.finish();
        QVERIFY(worldBounds(*o).right() < x + 3);                                       // never stored
    }
    void inkTexture() {
        const auto widest = [](double speed) {
            ink::StrokeBuilder b;
            b.begin(pen(Texture::Ink, 10), 1);
            for (int i = 0; i * 0.005 * speed <= 600; ++i) b.add({{i * 0.005 * speed, 0}, 0.6, true, i * 5000});
            const auto o = b.finish();
            const auto& p = o->as<StrokeData>()->points;
            if (p.first().pressure > 0.05f || p.last().pressure > 0.05f) return -1.0;       // thin ends
            float w = 0;
            for (const auto& q : ink::Geometry().ribbon(*o->as<StrokeData>(), 0.05).points) if (std::abs(q.center.x()) < 150) w = std::max(w, q.halfWidth * 2);
            return double(w);
        };
        const double slow = widest(100), fast = widest(2500);
        qInfo("Ink, 10 wide, pressure 0.6: %.1f slow, %.1f fast", slow, fast);
        QVERIFY(slow > 10 && fast > 2.5 && fast < slow * 0.75);
    }
    void strangeInput() {
        for (Texture t : {Texture::Pen, Texture::Ink, Texture::Pencil, Texture::Highlighter}) {
            ink::StrokeBuilder b;
            QVERIFY(!b.finish());
            b.add({{1, 1}, 0.5, true, 0});                        // without begin
            QVERIFY(!b.finish());
            b.begin(pen(t, 10), 1);
            for (int i = 0; i < 50; ++i) b.add({{5, 5}, 0.1 + i * 0.01, true, 0});       // a tap, same time
            const auto tap = b.finish();
            QVERIFY(tap);
            const double a = area(ink::Geometry().outline(*tap, 0.05));
            QVERIFY2(a > 30 && a < 160, qPrintable(QString::number(a)));
            QVERIFY(QLineF(tap->origin, {5, 5}).length() < 0.01);
            b.begin(pen(t, 10), 1);
            b.add({{NAN, 0}, 0.5, true, 0});
            QVERIFY(!b.finish());
            b.begin(pen(t, 10), 0);
            Rng r(3);
            for (int i = 0; i < 300; ++i) b.add({{r.u(-1e4, 1e4), r.u(-1e4, 1e4)}, r.u(-1, 2), i % 3 != 0, qint64(r.u(-1e6, 1e6))});
            b.add({{INFINITY, 0}, NAN, true, 0});
            const auto wild = b.finish();
            QVERIFY(wild && decodeObject(encodeObject(*wild)));
            for (const auto& p : wild->as<StrokeData>()->points) QVERIFY(std::isfinite(p.x) && std::isfinite(p.y) && p.pressure >= 0 && p.pressure <= 1);
        }
        ink::StrokeBuilder b;                                     // far away from the centre
        b.begin(pen(Texture::Pen, 3), 1);
        for (int i = 0; i < 100; ++i) b.add({QPointF(1e7, -1e7) + cursive(i * 0.005), 0.5, true, i * 5000});
        const auto o = b.finish();
        QVERIFY(QLineF(worldBounds(*o).center(), o->origin).length() < 1e-3 && worldBounds(*o).left() > 9.99e6);
    }
};
WB_TEST_MAIN(T)
#include "test_smoothing.moc"
