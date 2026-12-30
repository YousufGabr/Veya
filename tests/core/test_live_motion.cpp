// LiveMotion: what the others do, between two updates from the network.
#include "LiveMotion.h"
#include "TestMain.h"
#include <QtTest>
#include <cmath>

using namespace wb;

class LiveMotionTest : public QObject {
    Q_OBJECT
    const QString bob = QStringLiteral("bob");

    static LiveInkChunk chunk(const QString& user, int from, int count, int stable, bool reset = false, float y = 0) {
        LiveInkChunk c;
        c.userId = user;
        c.reset = reset;
        c.from = from;
        c.origin = {1000, 0};
        c.stablePoints = stable;
        for (int i = 0; i < count; ++i) c.points << InkPoint{float((from + i) * 10), y, 0.5f};
        return c;
    }

private slots:
    void pointerMovesEvenlyBetweenUpdates() {
        LiveMotion m;
        double x = 0, last = 0, largest = 0;
        for (qint64 now = 0; now < 2000; now += 8) {
            // 20 updates a second that arrive up to 10 ms early or late, from a pointer at 1 unit per ms
            const qint64 n = now / 50, due = n * 50 + (n % 3 == 1 ? 8 : 0);
            if (now >= due && now - 8 < due) m.cursor({bob, {double(n * 50), 0}, ToolId::Draw}, now);
            m.step(now);
            if (m.cursors().isEmpty()) continue;
            x = m.cursors().first().boardPos.x();
            if (now > 500) {
                QVERIFY(x >= last);
                largest = std::max(largest, x - last);
                QVERIFY2(double(now) - x < 130, "too far behind");
            }
            last = x;
        }
        QVERIFY2(largest < 20, qPrintable(QStringLiteral("jump of %1").arg(largest)));   // the updates alone jump by 50
    }

    void stopsWhenNothingMoves() {
        LiveMotion m;
        m.cursor({bob, {0, 0}, ToolId::Draw}, 0);
        m.cursor({bob, {50, 0}, ToolId::Draw}, 50);
        QVERIFY(m.moving());
        QVERIFY(m.step(1000).cursors);
        QVERIFY(!m.moving());
        QVERIFY(!m.step(1008).cursors);
        QCOMPARE(m.cursors().first().boardPos, QPointF(50, 0));     // exactly, and never beyond
    }

    void inkGrowsAndThePointerIsAtItsEnd() {
        LiveMotion m;
        m.cursor({bob, {990, 5}, ToolId::Draw}, 0);
        m.step(0);
        m.ink(chunk(bob, 0, 11, 5, true), 10);
        qsizetype before = 0;
        for (qint64 now = 10; now < 160; now += 8) {
            const auto f = m.step(now);
            const auto ink = m.ink(bob);
            QVERIFY(ink && ink->stroke.points.size() >= before && ink->stablePoints <= ink->stroke.points.size());
            before = ink->stroke.points.size();
            const InkPoint end = ink->stroke.points.last();
            const QPointF tip = ink->origin + QPointF(end.x, end.y), at = m.cursors().first().boardPos;
            QVERIFY(std::hypot(tip.x() - at.x(), tip.y() - at.y()) < 0.01);
            if (now == 10) QVERIFY(f.cursors && ink->stroke.points.size() < 11);
        }
        QCOMPARE(before, 11);
        m.endInk(bob, 200);
        m.step(400);
        QVERIFY(!m.ink(bob));
        QCOMPARE(m.cursors().first().boardPos, QPointF(1100, 0));
    }

    void changedEndOfAStrokeIsReplaced() {
        LiveMotion m;
        m.ink(chunk(bob, 0, 10, 4, true, 7), 0);
        m.step(500);
        m.ink(chunk(bob, 4, 8, 9, false, 1), 500);
        m.step(1000);
        const auto ink = m.ink(bob);
        QCOMPARE(ink->stroke.points.size(), 12);
        for (int i = 0; i < 12; ++i) QCOMPARE(ink->stroke.points[i], (InkPoint{float(i * 10), i < 4 ? 7.f : 1.f, 0.5f}));
        QCOMPARE(ink->stablePoints, 9);
    }

    void olderAppsOnlyAdd() {
        LiveMotion m;
        m.ink(chunk(bob, 0, 3, 0, true), 0);
        LiveInkChunk more = chunk(bob, 3, 2, 0);
        more.from = -1;
        m.ink(more, 80);
        m.step(1000);
        QCOMPARE(m.ink(bob)->stroke.points.size(), 5);
    }

    void joiningDuringAStroke() {
        LiveMotion m;
        m.ink(chunk(bob, 100, 5, 102), 0);
        m.ink(chunk(bob, 102, 6, 104), 50);
        m.step(1000);
        const auto ink = m.ink(bob);
        QCOMPARE(ink->origin, QPointF(1000, 0));
        QCOMPARE(ink->stroke.points.size(), 8);
        QCOMPARE(ink->stroke.points.last().x, 1070.f);
        QCOMPARE(ink->stablePoints, 4);
    }

    void movedObjectsGlide() {
        LiveMotion m;
        const QSet<ObjectId> ids{QUuid::createUuid()};
        m.lift(bob, ids, QTransform::fromTranslate(100, 0), 0);
        const auto f = m.step(20);
        QCOMPARE(f.lifts, QStringList{bob});
        QVERIFY(m.lifted(bob).dx() > 0 && m.lifted(bob).dx() < 100);
        m.step(500);
        QCOMPARE(m.lifted(bob), QTransform::fromTranslate(100, 0));
        QCOMPARE(m.liftedIds(bob), ids);
        m.endLift(bob);
        QVERIFY(m.step(508).lifts.isEmpty());
    }

    void cursorFollowsCurvedPathAt100ms() {
        LiveMotion m;
        // Initial position at (0, 0)
        m.cursor({bob, {0, 0}, ToolId::Draw}, 0);
        m.step(0);
        // 100 ms later, send an L-shaped path (0,0) -> (50,0) -> (50,50)
        m.cursor({bob, {50, 50}, ToolId::Draw, {{0, 0}, {50, 0}, {50, 50}}}, 100);
        // At midpoint (~57.5 ms into the 115 ms glide), pointer must be at the corner (50, 0), not cutting to (25, 25)
        m.step(158);
        const QPointF mid = m.cursors().first().boardPos;
        QVERIFY2(std::hypot(mid.x() - 50.0, mid.y() - 0.0) < 2.0,
                 qPrintable(QStringLiteral("expected near (50, 0), got (%1, %2)").arg(mid.x()).arg(mid.y())));
        m.step(400);
        QCOMPARE(m.cursors().first().boardPos, QPointF(50, 50));
    }
};

WB_TEST_MAIN(LiveMotionTest)
#include "test_live_motion.moc"
