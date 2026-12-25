#include "BoardFactory.h"
#include "TestMain.h"
#include <cmath>
using namespace wb;
static double area(const QVector<QPolygonF>& rings) {
    double a = 0;   // holes have the opposite direction, or are listed after the outer ring
    for (qsizetype i = 0; i < rings.size(); ++i) {
        double s = 0;
        const auto& r = rings[i];
        for (qsizetype k = 0; k < r.size(); ++k) { const auto &p = r[k], &q = r[(k + 1) % r.size()]; s += p.x() * q.y() - q.x() * p.y(); }
        a += i == 0 ? std::abs(s) / 2 : -std::abs(s) / 2;
    }
    return a;
}
class T : public QObject {
    Q_OBJECT
    static ObjectPtr draw(IStrokeBuilder& b, Texture t, double pressure, bool has = true) {
        b.begin({newId(), {}, t, 10, 0xff112233}, 1);
        for (int i = 0; i <= 60; ++i) b.add({{1000.0 + i * 5, 2000}, pressure, has, i * 5000});
        return b.finish();
    }
private slots:
    void strokes() {
        wbtest::Modules m;
        const auto b = m.services.newStroke();
        QVERIFY(!b->finish());
        for (Texture t : {Texture::Pen, Texture::Ink, Texture::Pencil, Texture::Highlighter}) {
            const auto o = draw(*b, t, 0.5);
            QVERIFY(o && !o->id.isNull() && o->z.isEmpty());
            QCOMPARE(o->type(), ObjectType::Stroke);
            QCOMPARE(o->as<StrokeData>()->color, 0xff112233u);
            QVERIFY(std::abs(o->origin.x() - 1150) < 6 && std::abs(o->origin.y() - 2000) < 1);
            const QRectF r = worldBounds(*o);
            QVERIFY(r.left() < 1006 && r.right() > 1290);
        }
        b->begin({newId(), {}, Texture::Pen, 10, 0xff000000}, 1);
        b->add({{5, 5}, 0.5, true, 0});
        QVERIFY(!b->live().stroke.points.isEmpty());
        const auto dot = b->finish();
        QVERIFY(dot && !m.services.ink->outline(*dot, 0.1).isEmpty());
        b->begin({newId(), {}, Texture::Pen, 10, 0xff000000}, 1);
        b->add({{5, 5}, 0.5, true, 0});
        b->cancel();
        QVERIFY(!b->finish());
    }
    void pressureChangesWidth() {
        wbtest::Modules m;
        const auto b = m.services.newStroke();
        const auto width = [&](Texture t, double p, bool has = true) {
            const auto o = draw(*b, t, p, has);
            const auto r = m.services.ink->ribbon(*o->as<StrokeData>(), 0.1);
            return 2 * r.points[r.points.size() / 2].halfWidth;
        };
        for (Texture t : {Texture::Pen, Texture::Ink, Texture::Pencil}) QVERIFY(width(t, 0.9) > width(t, 0.15) * 1.3);
        QCOMPARE(width(Texture::Highlighter, 0.9), 10.f);
        QCOMPARE(width(Texture::Highlighter, 0.1), 10.f);
        QVERIFY(std::abs(width(Texture::Pen, 0.5) - 10) < 0.5);
        QVERIFY(std::abs(width(Texture::Pen, 0.1, false) - 10) < 0.5);
    }
    void outlines() {
        wbtest::Modules m;
        const auto line = wbtest::shape(ShapeKind::Polygon, {0, 0}, {100, 60}, 4);
        const auto rings = m.services.ink->outline(*line, 0.05);
        QVERIFY(std::abs(area(rings) - (104 * 64 - 96 * 56)) < 12);
        const auto b = m.services.newStroke();
        for (Texture t : {Texture::Pen, Texture::Highlighter}) {      // 300 long, 10 wide, without gaps
            const auto v = m.services.ink->outline(*draw(*b, t, 0.5), 0.05);
            QCOMPARE(v.size(), 1);
            QVERIFY(std::abs(area(v) - 3000) < 150);
        }
        AssetMap a;
        for (const auto& o : wbtest::oneOfEach(a).objects) {
            if (!isInk(o->type())) continue;
            const auto v = m.services.ink->outline(*o, 0.1);
            QVERIFY(!v.isEmpty());
            for (const auto& r : v) { QVERIFY(r.size() >= 3); QVERIFY(localBounds(*o).adjusted(-1, -1, 1, 1).contains(r.boundingRect())); }
            QVERIFY(!m.services.ink->grainOutline(*o, 100000).isEmpty());
        }
    }
    void hits() {
        wbtest::Modules m;
        const auto box = rotated(wbtest::shape(ShapeKind::Polygon, {500, 500}, {200, 200}, 4), 45, {500, 500});
        QVERIFY(m.services.ink->hit(*box, {500, 500 - 100 * std::sqrt(2.0)}, 3));
        QVERIFY(!m.services.ink->hit(*box, {500, 500}, 3));
        QVERIFY(!m.services.ink->hit(*wbtest::emoji({0, 0}), {0, 0}, 3));
    }
    void erasing() {
        wbtest::Modules m;
        AssetMap a;
        const auto s = wbtest::stroke({0, 0}, {300, 0}, Texture::Pen, 6);
        QVERIFY(!m.services.ink->erase(s, {{150, 200}}, 10));
        QVERIFY(m.services.ink->erase(s, {{150, 0}}, 10));
        for (const auto& o : {wbtest::image({0, 0}, a), wbtest::pdfPage({0, 0}, a), wbtest::note({0, 0}, QStringLiteral("x"))})
            QVERIFY(!m.services.ink->erase(o, {{0, 0}}, 50));
        const auto all = m.services.ink->erase(s, {{-50, 0}, {350, 0}}, 40);
        QVERIFY(all && all->isEmpty());
    }
};
WB_TEST_MAIN(T)
#include "test_ink.moc"
