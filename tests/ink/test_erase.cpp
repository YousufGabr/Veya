#include "Grain.h"
#include "InkTest.h"
using namespace inktest;

class T : public QObject {
    Q_OBJECT
    ink::Geometry g;

    static double away(QPointF p, const QVector<QPointF>& path) {
        double d = INFINITY;
        for (qsizetype i = 0; i < path.size(); ++i) d = std::min(d, ink::distance(p, path[std::max<qsizetype>(0, i - 1)], path[i]));
        return d;
    }
    // Counts grid points in the original that the circle did not touch. Independent of Clipper2.
    double expected(const ObjectPtr& o, const QVector<QPointF>& path, double radius, double step) const {
        const auto rings = g.outline(*o, 0.01);
        QVector<QPointF> local;
        const auto back = worldTransform(*o).inverted();
        for (const auto& p : path) local << back.map(p);
        QRectF box;
        for (const auto& r : rings) box |= r.boundingRect();
        double n = 0;
        for (double y = box.top() + step * 0.41; y < box.bottom(); y += step) {
            std::vector<double> cuts;
            for (const auto& r : rings) for (qsizetype i = 0, m = r.size(), j = m - 1; i < m; j = i++)
                if ((r[i].y() > y) != (r[j].y() > y)) cuts.push_back(r[i].x() + (r[j].x() - r[i].x()) * (y - r[i].y()) / (r[j].y() - r[i].y()));
            std::sort(cuts.begin(), cuts.end());
            for (size_t k = 0; k + 1 < cuts.size(); k += 2)
                for (double x = box.left() + step * std::ceil((cuts[k] - box.left()) / step); x < cuts[k + 1]; x += step) n += away({x, y}, local) > radius;
        }
        return n * step * step;
    }
private slots:
    void remainingArea_data() {
        QTest::addColumn<ObjectPtr>("object"); QTest::addColumn<QVector<QPointF>>("path"); QTest::addColumn<double>("radius");
        const QVector<QPointF> across{{100, -60}, {120, 0}, {90, 70}}, along{{30, 4}, {90, 6}, {170, -3}}, spot{{100, 0}};
        const auto letters = moved(written(Texture::Pen, 5, 1.4), {120, 0});
        const auto marker = wbtest::stroke({0, 0}, {200, 0}, Texture::Highlighter, 50);
        const auto box = wbtest::shape(ShapeKind::Polygon, {100, 0}, {150, 80}, 8);
        const auto arrow = wbtest::shape(ShapeKind::Line, {100, 0}, {180, 20}, 9);
        const auto ell = wbtest::shape(ShapeKind::Ellipse, {100, 0}, {160, 90}, 7);
        for (double turn : {0.0, 33.0, 211.0}) {
            const auto t = [&](const ObjectPtr& o) { return rotated(o, turn, {100, 0}); };
            const auto w = [&](QVector<QPointF> v) {                  // the eraser meets the turned object at the same place
                QTransform m; m.translate(100, 0); m.rotate(turn); m.translate(-100, 0);
                for (auto& p : v) p = m.map(p);
                return v;
            };
            QTest::addRow("letters, across, %g", turn) << t(letters) << w(across) << 9.0;
            QTest::addRow("letters, along, %g", turn) << t(letters) << w(along) << 4.0;
            QTest::addRow("marker, inside, %g", turn) << t(marker) << w(spot) << 8.0;
            QTest::addRow("marker, inside, moving, %g", turn) << t(marker) << w(along) << 6.0;
            QTest::addRow("marker, across, %g", turn) << t(marker) << w(across) << 15.0;
            QTest::addRow("box, %g", turn) << t(box) << w(across) << 12.0;
            QTest::addRow("arrow, %g", turn) << t(arrow) << w({{185, -30}, {180, 40}}) << 6.0;
            QTest::addRow("ellipse, %g", turn) << t(ell) << w(across) << 12.0;
        }
    }
    void remainingArea() {
        QFETCH(ObjectPtr, object); QFETCH(QVector<QPointF>, path); QFETCH(double, radius);
        const auto left = g.erase(object, path, radius);
        QVERIFY(left);
        const double a = area(*left), b = expected(object, path, radius, 0.05), whole = area(g.outline(*object, 0.01));
        QVERIFY(b < whole * 0.999);
        QVERIFY2(std::abs(a - b) < 0.005 * b, qPrintable(QStringLiteral("left %1, expected %2 of %3").arg(a).arg(b).arg(whole)));
        for (const auto& o : *left) {
            const auto& f = *o->as<FragmentData>();
            QCOMPARE(problem(f.rings), QString());
            QVERIFY(o->id != object->id && !o->id.isNull());
            QCOMPARE(o->z, object->z);
            QCOMPARE(o->rotation, object->rotation);
            QVERIFY(signedArea(f.rings[0]) > 0);
            for (qsizetype i = 1; i < f.rings.size(); ++i) QVERIFY(signedArea(f.rings[i]) < 0);
            // Same place on the board: every corner lies in the original and not under the circle.
            const auto world = worldTransform(*o);
            for (const auto& p : f.rings[0]) {
                QVERIFY(g.hit(*object, world.map(p), 0.1));
                QVERIFY(away(world.map(p), path) > radius - 0.1);
            }
        }
    }
    void pieces() {
        const auto marker = wbtest::stroke({0, 0}, {200, 0}, Texture::Highlighter, 50);
        auto left = g.erase(marker, {{100, 0}}, 8);                     // a hole
        QVERIFY(left && left->size() == 1 && left->first()->as<FragmentData>()->rings.size() == 2);
        left = g.erase(marker, {{100, -50}, {100, 50}}, 8);             // cut in two
        QVERIFY(left && left->size() == 2);
        left = g.erase(left->first(), {{-20, 0}, {220, 0}}, 60);        // nothing left
        QVERIFY(left && left->isEmpty());
        // A ring around an island: both are kept as separate pieces.
        QVector<QPointF> circle;
        for (int i = 0; i <= 60; ++i) circle << QPointF(100 + 15 * std::cos(i * M_PI / 30), 15 * std::sin(i * M_PI / 30));
        left = g.erase(marker, circle, 4);
        QVERIFY(left && left->size() == 2);
    }
    void dashedLines() {                    // what is left on each side is one object, not one for every dash
        Object o = *wbtest::shape(ShapeKind::Line, {0, 0}, {400, 0}, 4);
        std::get<ShapeData>(o.data).style = LineStyle::Dashed;
        const auto line = makeObject(o);
        const double before = area(g.outline(*line, 0.02));
        auto left = g.erase(line, {{0, -30}, {0, 30}}, 25);
        QVERIFY(left && left->size() == 2);
        double after = 0;
        for (const auto& p : *left) {
            QVERIFY(p->as<FragmentData>()->rings.size() > 3);
            QVERIFY(decodeObject(encodeObject(*p)));
            after += area(p->as<FragmentData>()->rings);
        }
        QVERIFY(after < before * 0.92 && after > before * 0.8);
        const auto again = g.erase(left->first(), {left->first()->origin + QPointF(0, -30), left->first()->origin + QPointF(0, 30)}, 15);
        QVERIFY(again && again->size() == 1);
        QVERIFY(area(again->first()->as<FragmentData>()->rings) < area(left->first()->as<FragmentData>()->rings));
        const auto gone = g.erase(line, {{-220, 0}, {220, 0}}, 30);
        QVERIFY(gone && gone->isEmpty());
        const auto rings = g.outline(*line, 0.02);     // only through a gap: nothing happens
        for (double x = -150; x < 150; x += 0.25) if (!ink::inside(rings, {x - 1.5, 0}) && !ink::inside(rings, {x + 1.5, 0}) && !ink::inside(rings, {x, 0})) {
            QVERIFY(!g.erase(line, {{x, 0}}, 1));
            return;
        }
        QFAIL("no gap");
    }
    void untouched() {
        const auto s = rotated(wbtest::stroke({0, 0}, {200, 0}, Texture::Pen, 6), 45, {100, 0});
        QVERIFY(!g.erase(s, {{100, 60}}, 20));                          // inside the bounds, not on the line
        QVERIFY(!g.erase(s, {{1000, 1000}, {1100, 1000}}, 20));
        QVERIFY(!g.erase(s, {}, 20) && !g.erase(s, {{100, 0}}, 0) && !g.erase(s, {{NAN, 0}}, 5) && !g.erase(nullptr, {{0, 0}}, 5));
        QVERIFY(!g.erase(wbtest::shape(ShapeKind::Ellipse, {0, 0}, {200, 200}, 4), {{0, 0}, {20, 20}}, 30));   // the empty middle
        QVERIFY(!g.erase(wbtest::shape(ShapeKind::Polygon, {0, 0}, {200, 200}, 4), {{0, 0}}, 90));
        const auto end = wbtest::stroke({0, 0}, {100, 0}, Texture::Highlighter, 20);
        QVERIFY(!g.erase(end, {{106, 0}}, 5) && g.erase(end, {{104, 0}}, 5));   // flat end
    }
    void grainKeepsItsPlaceAndDensity() {                  // from the live line to the saved one and to its pieces
        StrokeData s{Texture::Pencil, 0xff000000, 12, {}, {}};
        for (int i = 0; i <= 40; ++i) s.points << InkPoint{float(300 + i * 5), 40, i < 20 ? 0.2f : 0.9f};
        Object raw; raw.origin = {1000, 500}; raw.data = s;
        const auto o = recentred(Object(raw));
        const auto* t = o->as<StrokeData>();
        QVERIFY(QLineF(o->origin - t->grainOffset, raw.origin).length() < 1e-3);
        const auto back = decodeObject(encodeObject(*o));
        QVERIFY(back);
        QCOMPARE((*back.value)->as<StrokeData>()->grainOffset, t->grainOffset);
        const auto left = g.erase(o, {{1400, 400}, {1400, 700}}, 8);
        QVERIFY(left && left->size() == 2);
        for (const auto& p : *left) {
            const auto* f = p->as<FragmentData>();
            QVERIFY(QLineF(p->origin - f->grainOffset, raw.origin).length() < 1e-3);
            QVERIFY(std::abs(f->grainPressure - (p->origin.x() < 1400 ? 0.2 : 0.9)) < 0.05);
        }
    }
    void grainStaysInPlace() {
        const auto s = rotated(written(Texture::Pencil, 8, 1), 20, {0, 0});
        auto left = *g.erase(s, {{10, -60}, {10, 60}}, 5);
        QVERIFY(!left.isEmpty());
        const auto again = g.erase(left.first(), {{-10, -60}, {-10, 60}}, 3);
        if (again) left += *again;
        const auto back = worldTransform(*s).inverted();
        for (const auto& o : left) {
            const auto& f = *o->as<FragmentData>();
            QCOMPARE(f.texture, Texture::Pencil);
            for (const auto& p : f.rings[0])
                QVERIFY(QLineF(p + f.grainOffset, back.map(worldTransform(*o).map(p)) + s->as<StrokeData>()->grainOffset).length() < 1e-6);
        }
    }
    void fragmentsWithAnyDirection() {      // rings from other sources may all turn the same way
        Object o;
        FragmentData f;
        f.rings = {QPolygonF{{-50, -50}, {50, -50}, {50, 50}, {-50, 50}}, QPolygonF{{-20, -20}, {20, -20}, {20, 20}, {-20, 20}}};
        o.data = f;
        const auto left = g.erase(makeObject(o), {{-50, 0}, {-30, 0}}, 5);
        QVERIFY(left);
        QVERIFY2(std::abs(area(*left) - (10000 - 1600 - 200 - 13 * M_PI)) < 45, qPrintable(QString::number(area(*left))));
        QVERIFY(!g.erase(makeObject(o), {{0, 0}}, 10));                 // in the hole
    }
    void pointLimit() {
        FragmentData f;
        f.rings = {{}};
        for (int i = 0; i < 60000; ++i) { const double t = i * M_PI / 30000, r = 900 + 4 * std::sin(i * 0.9); f.rings[0] << QPointF(r * std::cos(t), r * std::sin(t)); }
        Object q;
        q.data = f;
        const auto left = g.erase(makeObject(q), {{0, 0}, {20, 0}}, 5);
        QVERIFY(left && left->size() == 1);
        qsizetype n = 0;
        for (const auto& r : left->first()->as<FragmentData>()->rings) n += r.size();
        qInfo("60,000 points became %lld", qint64(n));
        QVERIFY(n <= tuning::MaxPiecePoints && n > 1000);
        QCOMPARE(problem(left->first()->as<FragmentData>()->rings), QString());
    }
    void longPath() {                       // 30 seconds of rubbing within one gesture
        const auto marker = wbtest::stroke({0, 0}, {1000, 0}, Texture::Highlighter, 300);
        Rng r(2);
        QVector<QPointF> path;
        for (int i = 0; i < 6000; ++i) path << QPointF(20 + i * 0.16, 110 * std::sin(i * 0.11)) + QPointF(r.normal(), r.normal()) * 0.2;
        QElapsedTimer t; t.start();
        const auto left = g.erase(marker, path, 10);
        qInfo("path of 6,000 points: %lld ms, %lld pieces", t.elapsed(), qint64(left->size()));
        QVERIFY(left && t.elapsed() < 1000);
    }
};
WB_TEST_MAIN(T)
#include "test_erase.moc"
