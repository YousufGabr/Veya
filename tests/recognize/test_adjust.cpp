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
        const auto start = line({0, 0}, {100, 50});
        auto r = s.adjust(start, {99, 52}, {129, 92}, false);            // moves by 30, 40
        QVERIFY(near(world(r, r.shape.vertices[0]), {0, 0}));
        QVERIFY(near(world(r, r.shape.vertices[1]), {130, 90}));
        QVERIFY(near(r.shape.vertices[0] + r.shape.vertices[1], {0, 0}));  // origin stays the middle
        QVERIFY(r.shape.headEnd);
        r = s.adjust(start, {1, 1}, {-39, 1}, false);                    // the other end
        QVERIFY(near(world(r, r.shape.vertices[0]), {-40, 0}));
        QVERIFY(near(world(r, r.shape.vertices[1]), {100, 50}));
        r = s.adjust(start, {100, 50}, {120, 4}, false);                 // snaps to horizontal
        QCOMPARE(world(r, r.shape.vertices[1]).y(), 0.0);
        r = s.adjust(start, {100, 50}, {170, 60}, true);                 // direction kept
        QVERIFY(std::abs(cross(world(r, r.shape.vertices[1]), {100, 50})) < 1e-6);
    }
    void trembling() {
        for (const auto& start : {line({0, 0}, {100, 50}), box({5, 5}, 120, 80, 20)}) {
            const auto r = s.adjust(start, {60, 40}, {60, 40}, false);
            QCOMPARE(r.origin, start.origin);
            QCOMPARE(r.shape.vertices, start.shape.vertices);
        }
    }
    void oppositeCornerStays() {
        for (const auto kind : {ShapeKind::Polygon, ShapeKind::Ellipse}) for (const double angle : {0.0, 30.0, 200.0})
            for (const bool keep : {false, true}) for (int c = 0; c < 4; ++c) {
                const auto start = box({40, -20}, 120, 80, angle, kind);
                const QPointF at(c % 2 ? 60 : -60, c / 2 ? 40 : -40);
                const QPointF corner = world(start, at), by(17, -9);
                const auto r = s.adjust(start, corner, corner + by, keep);
                const auto half = [](const RecognizedShape& q) {
                    return q.shape.kind == ShapeKind::Ellipse ? q.shape.vertices[0] : q.shape.vertices[2];
                };
                const QPointF h = half(r), sign(c % 2 ? 1 : -1, c / 2 ? 1 : -1);
                QVERIFY(near(world(r, {-h.x() * sign.x(), -h.y() * sign.y()}), world(start, -at)));
                if (keep) QVERIFY(std::abs(h.x() / h.y() - 1.5) < 1e-6);
                else QVERIFY(near(world(r, {h.x() * sign.x(), h.y() * sign.y()}), corner + by));
                QCOMPARE(r.rotation, start.rotation);
            }
    }
    void neverFlips() {
        const auto r = s.adjust(box({0, 0}, 100, 100, 0), {50, 50}, {-500, -500}, false);
        QCOMPARE(r.shape.vertices[2].x() - r.shape.vertices[0].x(), 4.0);
        QCOMPARE(r.shape.vertices[2].y() - r.shape.vertices[0].y(), 4.0);
    }
};
QTEST_APPLESS_MAIN(T)
#include "test_adjust.moc"
