#include "Grain.h"
#include "InkTest.h"
using namespace inktest;

class T : public QObject {
    Q_OBJECT
    ink::Geometry g;

    // Area of a ribbon exactly as a graphics card fills it: triangles between neighbouring points and round
    // ends, sampled on a fine grid. Independent of the outline code.
    static double ribbonArea(const Ribbon& r, double step) {
        QRectF box;
        for (const auto& p : r.points) box |= QRectF(p.center.x() - double(p.halfWidth), p.center.y() - double(p.halfWidth), 2 * double(p.halfWidth), 2 * double(p.halfWidth));
        const int w = int(box.width() / step) + 2, h = int(box.height() / step) + 2;
        std::vector<char> on(size_t(w) * size_t(h), 0);
        const auto fill = [&](QRectF b, auto in) {
            for (int j = std::max(0, int((b.top() - box.top()) / step)); j <= std::min(h - 1, int((b.bottom() - box.top()) / step) + 1); ++j)
                for (int i = std::max(0, int((b.left() - box.left()) / step)); i <= std::min(w - 1, int((b.right() - box.left()) / step) + 1); ++i)
                    if (in(QPointF(box.left() + (i + 0.37) * step, box.top() + (j + 0.61) * step))) on[size_t(j) * size_t(w) + size_t(i)] = 1;
        };
        const auto tri = [&](QPointF a, QPointF b, QPointF c) {
            const auto s = [](QPointF p, QPointF q, QPointF x) { return (q.x() - p.x()) * (x.y() - p.y()) - (q.y() - p.y()) * (x.x() - p.x()); };
            fill(QPolygonF({a, b, c}).boundingRect(), [&](QPointF p) { const double u = s(a, b, p), v = s(b, c, p), t = s(c, a, p); return (u >= 0 && v >= 0 && t >= 0) || (u <= 0 && v <= 0 && t <= 0); });
        };
        const auto side = [](const RibbonPoint& p, double f) { return p.center + QPointF(double(p.normal.x()), double(p.normal.y())) * (f * double(p.halfWidth)); };
        for (qsizetype i = 1; i < r.points.size(); ++i) {
            const auto &a = r.points[i - 1], &b = r.points[i];
            tri(side(a, 1), side(a, -1), side(b, 1));
            tri(side(a, -1), side(b, 1), side(b, -1));
        }
        if (r.roundCaps) for (const auto& p : {r.points.first(), r.points.last()}) {
            const double q = double(p.halfWidth);
            fill({p.center.x() - q, p.center.y() - q, 2 * q, 2 * q}, [&](QPointF x) { return QLineF(x, p.center).length() <= q; });
        }
        return double(std::count(on.begin(), on.end(), 1)) * step * step;
    }
private slots:
    void checkerFindsCrossings() {
        QVERIFY(!problem({QPolygonF{{0, 0}, {10, 10}, {10, 0}, {0, 9}}}).isEmpty());
        QCOMPARE(problem({QPolygonF{{0, 0}, {10, 0}, {10, 10}, {0, 9}}}), QString());
    }
    void pressureChangesWidth() {
        for (Texture t : {Texture::Pen, Texture::Ink, Texture::Pencil, Texture::Highlighter}) {
            const auto width = [&](double p) {
                StrokeData s{t, 0xff000000, 10, {{-100, 0, float(p)}, {0, 0, float(p)}, {100, 0, float(p)}}};
                return 2 * double(g.ribbon(s, 0.05).points[1].halfWidth);
            };
            const auto range = tuning::widthRange(t);
            QVERIFY(range.max <= maxWidthFactor(t));
            QVERIFY(std::abs(width(0.5) - 10) < 1e-4);
            QVERIFY(std::abs(width(0) - 10 * range.min) < 1e-4 && std::abs(width(1) - 10 * range.max) < 1e-4);
            for (double p = 0; p < 0.95; p += 0.05) {
                if (t == Texture::Highlighter) QCOMPARE(width(p), 10.0);
                else QVERIFY(width(p + 0.05) > width(p) + 0.2);
            }
        }
    }
    void outlineEqualsRibbon_data() {
        QTest::addColumn<int>("texture"); QTest::addColumn<double>("thickness"); QTest::addColumn<int>("kind");
        const char* kinds[] = {"handwriting", "zigzag", "random", "loop smaller than the pen"};
        for (int t = 0; t < 4; ++t) for (double w : {2.0, 8.0, 30.0}) for (int k = 0; k < 4; ++k)
            QTest::addRow("texture %d, %g wide, %s", t, w, kinds[k]) << t << w << k;
    }
    void outlineEqualsRibbon() {
        QFETCH(int, texture); QFETCH(double, thickness); QFETCH(int, kind);
        StrokeData s{Texture(texture), 0xff000000, float(thickness), {}};
        Rng r(5);
        if (kind == 0) s = *written(Texture(texture), float(thickness), 1.2)->as<StrokeData>();
        if (kind == 1) for (int i = 0; i < 12; ++i) s.points << InkPoint{float(i % 2 * 80), float(i * 4), float(r.u(0, 1))};
        if (kind == 2) for (int i = 0; i < 40; ++i) s.points << InkPoint{float(r.u(0, 200)), float(r.u(0, 200)), float(r.u(0, 1))};
        if (kind == 3) for (int i = 0; i < 40; ++i) s.points << InkPoint{float(thickness * 0.3 * std::cos(i * 0.3)), float(thickness * 0.3 * std::sin(i * 0.3)), 0.5f};
        Object o;
        o.data = s;
        const auto ribbon = g.ribbon(s, 0.02);
        for (const auto& p : ribbon.points) QVERIFY(std::abs(p.normal.length() - 1) < 1e-4f && std::isfinite(p.halfWidth));
        const auto rings = g.outline(o, 0.04);
        const double a = ribbonArea(ribbon, thickness < 5 ? 0.05 : 0.1), b = area(rings);
        QVERIFY2(std::abs(a - b) < 0.01 * a, qPrintable(QStringLiteral("ribbon %1, outline %2").arg(a).arg(b)));
        QCOMPARE(problem(rings), QString());
        // No spikes: nothing is further from the centre line than half the widest line.
        const double most = thickness * maxWidthFactor(s.texture) / 2 + 0.05;
        for (const auto& ring : rings) for (const auto& p : ring) {
            double best = INFINITY;
            for (qsizetype i = 1; i < ribbon.points.size(); ++i) best = std::min(best, ink::distance(p, ribbon.points[i - 1].center, ribbon.points[i].center));
            QVERIFY2(best < most, qPrintable(QStringLiteral("%1 > %2").arg(best).arg(most)));
        }
        const QRectF bounds = localBounds(o).adjusted(-0.5, -0.5, 0.5, 0.5);
        for (const auto& ring : rings) QVERIFY(bounds.contains(ring.boundingRect()));
    }
    void shapes() {
        const auto ell = wbtest::shape(ShapeKind::Ellipse, {0, 0}, {200, 120}, 6);
        double around = 0;                                        // a line's area is its length times its width
        for (int i = 0; i < 100000; ++i) { const double t = i * 2 * M_PI / 100000; around += std::hypot(100 * std::sin(t), 60 * std::cos(t)) * 2 * M_PI / 100000; }
        QVERIFY(std::abs(area(g.outline(*ell, 0.02)) - 6 * around) < 6);
        const auto flat = wbtest::shape(ShapeKind::Ellipse, {0, 0}, {200, 2}, 10);       // no hole left
        QCOMPARE(g.outline(*flat, 0.02).size(), 1);
        for (Texture t : {Texture::Pen, Texture::Highlighter}) for (bool a : {false, true}) for (bool b : {false, true}) {
            Object o;
            ShapeData s;
            s.vertices = {{-100, -20}, {100, 20}}; s.thickness = 5; s.headStart = a; s.headEnd = b; s.texture = t;
            o.data = s;
            const auto rings = g.outline(o, 0.02);
            QCOMPARE(rings.size(), 1);
            QCOMPARE(problem(rings), QString());
            QVERIFY(localBounds(o).adjusted(-0.1, -0.1, 0.1, 0.1).contains(rings[0].boundingRect()));
            if (b) {                                              // the tip is sharp and complete
                const QPointF tip = arrowHeads(s).first()[0];
                double best = INFINITY;
                for (const auto& p : rings[0]) best = std::min(best, QLineF(p, tip).length());
                QVERIFY(best < 0.05);
            }
        }
        Rng r(9);
        for (int i = 0; i < 300; ++i) {                           // any polygon, any thickness
            ShapeData s;
            s.kind = ShapeKind::Polygon;
            for (int k = 0, n = 3 + int(r.u(0, 6)); k < n; ++k) s.vertices << QPointF(r.u(-80, 80), r.u(-80, 80));
            s.thickness = float(r.u(0.5, 25));
            Object o;
            o.data = s;
            const auto rings = g.outline(o, 0.05);
            QCOMPARE(problem(rings), QString());
            for (const auto& ring : rings) QVERIFY(localBounds(o).adjusted(-0.1, -0.1, 0.1, 0.1).contains(ring.boundingRect()));
        }
    }
    void lineStyles() {
        const auto styled = [](const ObjectPtr& o, LineStyle s) { Object n = *o; std::get<ShapeData>(n.data).style = s; return makeObject(std::move(n)); };
        for (Texture t : {Texture::Pen, Texture::Highlighter}) for (LineStyle s : {LineStyle::Dashed, LineStyle::Dotted}) for (float w : {1.f, 3.f, 12.f}) {
            const auto count = [&](ShapeKind k, QSizeF size) {
                Object o = *styled(wbtest::shape(k, {0, 0}, size, w), s);
                std::get<ShapeData>(o.data).texture = t;
                const auto rings = g.outline(o, 0.05);
                if (const QString p = problem(rings); !p.isEmpty()) qWarning() << p;
                for (const auto& r : rings) if (!localBounds(o).adjusted(-0.1, -0.1, 0.1, 0.1).contains(r.boundingRect())) return -1;
                const double full = area(g.outline(ink::solid(o), 0.05)), seen = area(rings);
                return seen > full * 0.15 && seen < full * 0.85 ? int(rings.size()) : -2;
            };
            QVERIFY(count(ShapeKind::Line, {300, 0}) >= 4);
            QVERIFY(count(ShapeKind::Ellipse, {300, 200}) >= 8);
            // A dash or dot covers every corner.
            const auto box = styled(wbtest::shape(ShapeKind::Polygon, {0, 0}, {300, 200}, w), s);
            QVERIFY(count(ShapeKind::Polygon, {300, 200}) >= 8);
            const auto rings = g.outline(*box, 0.05);
            for (const QPointF v : box->as<ShapeData>()->vertices) QVERIFY(ink::inside(rings, v * 0.9999));
            // Both ends of a line are covered, and the gaps can be hit as well.
            const auto line = styled(wbtest::shape(ShapeKind::Line, {0, 0}, {300, 0}, w), s);
            const auto l = g.outline(*line, 0.05);
            QVERIFY(ink::inside(l, {-149.9, 0}) && ink::inside(l, {149.9, 0}));
            int gaps = 0;
            for (double x = -149; x < 149; x += 0.5) { gaps += !ink::inside(l, {x, 0}); QVERIFY(g.hit(*line, {x, 0}, 0)); }
            QVERIFY(gaps > 50);
        }
        // Tiny shapes stay visible, enormous ones do not get out of hand.
        for (LineStyle s : {LineStyle::Dashed, LineStyle::Dotted}) for (ShapeKind k : {ShapeKind::Line, ShapeKind::Polygon, ShapeKind::Ellipse}) {
            QVERIFY(!g.outline(*styled(wbtest::shape(k, {0, 0}, {4, 4}, 6), s), 0.05).isEmpty());
            const auto huge = g.outline(*styled(wbtest::shape(k, {0, 0}, {1e6, 5e5}, 1), s), 1);
            QVERIFY(huge.size() > 100 && huge.size() <= 1010);
        }
    }
    void hits() {
        const auto s = written(Texture::Pen, 4, 1);
        const auto r = g.ribbon(*s->as<StrokeData>(), 0.05);
        const auto turned = rotated(s, 77, {500, 300});
        const auto world = worldTransform(*turned);
        for (qsizetype i = 0; i < r.points.size(); i += 7) QVERIFY(g.hit(*turned, world.map(r.points[i].center), 0));
        const auto line = wbtest::shape(ShapeKind::Line, {0, 0}, {100, 0}, 4);
        QVERIFY(g.hit(*line, {0, 4.9}, 3) && !g.hit(*line, {0, 5.2}, 3));
        const auto ell = wbtest::shape(ShapeKind::Ellipse, {0, 0}, {100, 100}, 4);
        QVERIFY(g.hit(*ell, {50, 0}, 1) && !g.hit(*ell, {0, 0}, 6) && !g.hit(*ell, {38, 38}, 0.1) && g.hit(*ell, {35.4, 35.4}, 0.1));
        const auto marker = wbtest::stroke({0, 0}, {100, 0}, Texture::Highlighter, 20);
        QVERIFY(g.hit(*marker, {102, 9}, 3) && !g.hit(*marker, {105, 0}, 3) && g.hit(*marker, {50, 12}, 3) && !g.hit(*marker, {50, 14}, 3));
    }
    void grainAgreesWithTheFunction() {
        const double pressure[] = {0.1, 0.5, 0.95};
        double covered[3];
        for (int k = 0; k < 3; ++k) {
            StrokeData s{Texture::Pencil, 0xff000000, 12, {{-60, -10, float(pressure[k])}, {0, 5, float(pressure[k])}, {60, -10, float(pressure[k])}}};
            Object o;
            o.data = s;
            const auto outline = g.outline(o, 0.02), found = g.grainOutline(o, 10'000'000);
            QCOMPARE(problem(found), QString());
            const auto path = painterPath(found), whole = painterPath(outline);
            Rng r(1);
            int same = 0, n = 0, in = 0;
            while (n < 6000) {
                const QPointF p(r.u(-70, 70), r.u(-20, 15));
                if (!whole.contains(p)) { QVERIFY(!path.contains(p) || g.hit(o, p, 0.05)); continue; }
                const bool a = path.contains(p), b = grain(p, float(pressure[k])) >= 0.5f;
                same += a == b; in += a; ++n;
            }
            covered[k] = double(in) / n;
            qInfo("pressure %.2f: %.1f%% covered, %.1f%% of places agree, %lld points", pressure[k], 100 * covered[k], 100.0 * same / n,
                  qint64(std::accumulate(found.begin(), found.end(), qsizetype(0), [](qsizetype a, const QPolygonF& p) { return a + p.size(); })));
            QVERIFY(same > 0.96 * n);
        }
        QVERIFY(covered[0] < covered[1] - 0.1 && covered[1] < covered[2] - 0.05);
    }
    void grainBudget() {
        const auto count = [](const QVector<QPolygonF>& v) { qsizetype n = 0; for (const auto& r : v) n += r.size(); return n; };
        const auto o = written(Texture::Pencil, 6, 2);
        qsizetype before = count(g.grainOutline(*o, 10'000'000));
        for (qsizetype most : {20000, 3000, 1000, 300, 60}) {
            const auto v = g.grainOutline(*o, most);
            QVERIFY(!v.isEmpty() && count(v) <= most && count(v) <= before);
            before = count(v);
        }
        QElapsedTimer timer;                                      // a huge shape stays within time and memory
        timer.start();
        Object big;
        ShapeData s;
        s.kind = ShapeKind::Ellipse; s.vertices = {{20000, 15000}}; s.thickness = 20; s.texture = Texture::Pencil;
        big.data = s;
        const auto v = g.grainOutline(big, 200000);
        qInfo("shape of 40,000 units: %lld points in %lld ms", qint64(count(v)), timer.elapsed());
        QVERIFY(count(v) <= 200000 && timer.elapsed() < 20000);
    }
};
WB_TEST_MAIN(T)
#include "test_outline.moc"
