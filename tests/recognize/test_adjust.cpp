#include "RecognizeGeometry.h"
#include "ShapeRecognizer.h"
#include <QTest>
using namespace wb;
using namespace wb::geo;
class T : public QObject {
    Q_OBJECT
    ShapeRecognizer s;
    static RecognizedShape line(QPointF a, QPointF b) {
        RecognizedShape r;
        r.origin = (a + b) / 2;
        r.shape.kind = ShapeKind::Line;
        r.shape.vertices = {a - r.origin, b - r.origin};
        r.shape.headEnd = true;
        return r;
    }
    static RecognizedShape box(QPointF c, double w, double h, double angle, ShapeKind k = ShapeKind::Polygon) {
        RecognizedShape r;
        r.origin = c;
        r.rotation = angle;
        r.shape.kind = k;
        if (k == ShapeKind::Ellipse) r.shape.vertices = {{w / 2, h / 2}};
        else r.shape.vertices = {{-w / 2, -h / 2}, {w / 2, -h / 2}, {w / 2, h / 2}, {-w / 2, h / 2}};
        return r;
    }
    static QPointF world(const RecognizedShape& r, QPointF p) { return r.origin + turned(p, r.rotation); }
    static bool near(QPointF a, QPointF b) { return dist(a, b) < 1e-6; }
private slots:
    void lineEndFollows() {
        auto start = line({0, 0}, {100, 50});
        for (const QPointF held : {QPointF(99, 52), QPointF(80, 60)}) {   // an arrow is held at its head
            const auto r = s.adjust(start, held, {129, 92}, false);
            QVERIFY(near(world(r, r.shape.vertices[0]), {0, 0}));
            QVERIFY(near(world(r, r.shape.vertices[1]), {129, 92}));
            QVERIFY(near(r.shape.vertices[0] + r.shape.vertices[1], {0, 0}));  // origin stays the middle
            QVERIFY(r.shape.headEnd);
        }
        auto r = s.adjust(start, {100, 50}, {120, 2}, false);            // snaps to horizontal, but only when very near
        QCOMPARE(world(r, r.shape.vertices[1]).y(), 0.0);
        r = s.adjust(start, {100, 50}, {120, 7}, false);
        QVERIFY(near(world(r, r.shape.vertices[1]), {120, 7}));
        r = s.adjust(start, {100, 50}, {100, 80}, true);                 // Shift: steps of 45 degrees
        QVERIFY(std::abs(world(r, r.shape.vertices[1]).x() - world(r, r.shape.vertices[1]).y()) < 1e-6);
        start.shape.headEnd = false;
        r = s.adjust(start, {1, 1}, {-39, 1}, false);                    // without a head: the nearer end
        QVERIFY(near(world(r, r.shape.vertices[1]), {100, 50}));
        QVERIFY(near(world(r, r.shape.vertices[0]), {-39, 1}));
        QCOMPARE(s.adjust(start, {1, 1}, {99, 50}, false).shape.vertices, start.shape.vertices);   // never too short
    }
    void trembling() {
        for (const auto& start : {line({0, 0}, {100, 50}), box({5, 5}, 120, 80, 20)}) {
            const auto r = s.adjust(start, {60, 40}, {60, 40}, false);
            QCOMPARE(r.origin, start.origin);
            QCOMPARE(r.shape.vertices, start.shape.vertices);
        }
    }
    void turnsAndGrowsAroundTheMiddle() {
        for (const auto kind : {ShapeKind::Polygon, ShapeKind::Ellipse}) for (const double angle : {0.0, 30.0, 200.0})
            for (const double by : {0.0, 25.0, 130.0, -60.0}) for (const double size : {0.5, 1.0, 3.0}) {
                const auto start = box({40, -20}, 120, 80, angle, kind);
                const QPointF held = world(start, {-60, -40}), to = start.origin + turned(held - start.origin, by) * size;
                const auto r = s.adjust(start, held, to, false);
                QCOMPARE(r.origin, start.origin);
                QVERIFY(near(r.shape.vertices[0], start.shape.vertices[0] * size));
                QVERIFY(near(world(r, QPointF(-60, -40) * size), to));    // the held place stays under the pen
                QVERIFY(r.rotation >= 0 && r.rotation < 360);
            }
        const auto start = box({0, 0}, 120, 80, 0);
        QCOMPARE(s.adjust(start, {60, 40}, turned({60, 40}, 6), false).rotation, 0.0);     // snaps when nearly upright
        QCOMPARE(s.adjust(start, {60, 40}, turned({60, 40}, 86), false).rotation, 90.0);
        QVERIFY(std::abs(s.adjust(start, {60, 40}, turned({60, 40}, 12), false).rotation - 12) < 1e-6);
        QCOMPARE(s.adjust(start, {60, 40}, turned({60, 40}, 50), true).rotation, 45.0);    // Shift
    }
    void staysASize() {
        const auto start = box({0, 0}, 100, 100, 0);
        const auto r = s.adjust(start, {50, 50}, {0.001, 0}, false);
        QVERIFY(std::abs(r.shape.vertices[2].x() - r.shape.vertices[0].x() - 4) < 1e-6);
        // Held in the middle, for example after a spiral: no wild turning or growing
        const auto m = s.adjust(start, {0.01, 0}, {0, 20}, false);
        QCOMPARE(m.rotation, 0.0);
        QVERIFY(m.shape.vertices[2].x() < 100);
    }
};
QTEST_APPLESS_MAIN(T)
#include "test_adjust.moc"
