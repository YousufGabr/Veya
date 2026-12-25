#include "Recorder.h"
using namespace wb;
using namespace wbtest;
static void wheel(TestBoard& b, QPointF p, QPoint angle, Qt::KeyboardModifiers m = {}) {
    QWheelEvent e(p, b.view.mapToGlobal(p), {}, angle, {}, m, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(&b.view, &e);
}
static bool near(QPointF a, QPointF b) { return QLineF(a, b).length() < 1e-6; }
class T : public QObject {
    Q_OBJECT
    QPointingDevice* m_touch = nullptr;
private slots:
    void initTestCase() { m_touch = QTest::createTouchDevice(); }
    void wheelZoomsAndPans() {
        TestBoard b;
        const QPointF p(200, 150);
        const QPointF under = b.canvas->toBoard(p);
        wheel(b, p, {0, 120});
        QVERIFY(std::abs(b.canvas->view().zoom - 1.2) < 1e-9);
        QVERIFY(near(b.canvas->toBoard(p), under));
        wheel(b, p, {0, -120});
        QVERIFY(std::abs(b.canvas->view().zoom - 1) < 1e-9);
        QVERIFY(near(b.canvas->view().center, {0, 0}));
        wheel(b, p, {0, 120}, Qt::ShiftModifier);
        QVERIFY(near(b.canvas->view().center, {-100, 0}));
        wheel(b, p, {-120, 0});                                    // tilted wheel, or Alt
        QVERIFY(near(b.canvas->view().center, {0, 0}));
        b.panel()->setVisible(true);
        wheel(b, {770, 30}, {0, 120});
        QCOMPARE(b.canvas->view().zoom, 1.0);
        // small steps: a touchpad
        wheel(b, p, {12, 36});
        QVERIFY(near(b.canvas->view().center, {-10, -30}));
        wheel(b, p, {0, 120});                                     // a whole notch within the same movement
        QCOMPARE(b.canvas->view().zoom, 1.0);
        wheel(b, p, {0, 12}, Qt::ControlModifier);                 // pinching
        QVERIFY(b.canvas->view().zoom > 1.05 && b.canvas->view().zoom < 1.2);
    }
    void panFollowsThePointer() {
        TestBoard b;
        b.canvas->setView({{10, 20}, 2}, false);
        key(b, QEvent::KeyPress, Qt::Key_Space);
        const QPointF held = b.canvas->toBoard({300, 300});
        b.mouseWindow(QEvent::MouseButtonPress, {300, 300});
        QCOMPARE(b.canvas->item()->cursor().shape(), Qt::ClosedHandCursor);
        b.mouseWindow(QEvent::MouseMove, {350, 280});
        QVERIFY(near(b.canvas->toBoard({350, 280}), held));
        b.mouseWindow(QEvent::MouseButtonRelease, {380, 280});
        QVERIFY(near(b.canvas->toBoard({380, 280}), held));
        QCOMPARE(b.canvas->item()->cursor().shape(), Qt::OpenHandCursor);
        key(b, QEvent::KeyRelease, Qt::Key_Space);
        QCOMPARE(b.canvas->item()->cursor().shape(), Qt::ArrowCursor);
        QCOMPARE(b.selection.ids().size(), 0);
    }
    void twoFingers() {
        TestBoard b;
        const QPointF one = b.canvas->toBoard({300, 300});
        QTest::touchEvent(&b.view, m_touch).press(0, QPoint(300, 300)).press(1, QPoint(400, 300));
        QTest::touchEvent(&b.view, m_touch).move(0, QPoint(250, 320)).move(1, QPoint(450, 320));
        QVERIFY(std::abs(b.canvas->view().zoom - 2) < 1e-6);
        QVERIFY(near(b.canvas->toBoard({250, 320}), one));
        QTest::touchEvent(&b.view, m_touch).release(1, QPoint(450, 320)).move(0, QPoint(260, 320));
        const auto v = b.canvas->view();
        QTest::touchEvent(&b.view, m_touch).move(0, QPoint(500, 320));    // the last finger moves nothing
        QTest::touchEvent(&b.view, m_touch).release(0, QPoint(500, 320));
        QCOMPARE(b.canvas->view().center, v.center);
        QCOMPARE(b.doc().count(), 0);
    }
    void oneFinger() {
        TestBoard b;
        Log log;
        record(b, log);
        QTest::touchEvent(&b.view, m_touch).press(0, QPoint(300, 300));   // no pen on this computer
        QTest::touchEvent(&b.view, m_touch).move(0, QPoint(350, 300));
        QTest::touchEvent(&b.view, m_touch).release(0, QPoint(350, 300));
        QCOMPARE(log.take(), QStringLiteral("Select:press Select:release"));
        QTest::touchEvent(&b.view, m_touch).press(0, QPoint(300, 300));
        QTest::touchEvent(&b.view, m_touch).stationary(0).press(1, QPoint(400, 300));   // a second one: moving the view
        QTest::touchEvent(&b.view, m_touch).release(0, QPoint(300, 300)).release(1, QPoint(400, 300));
        QCOMPARE(log.take(), QStringLiteral("Select:press Select:cancel"));

        // The hand rests while the pen is used: before, during and after.
        TabletSim pen(&b.view);
        QTest::touchEvent(&b.view, m_touch).press(0, QPoint(300, 300)).press(1, QPoint(420, 340));
        pen.proximity(true);
        pen.press({200, 200});
        const auto v = b.canvas->view();
        QTest::touchEvent(&b.view, m_touch).move(0, QPoint(340, 300)).move(1, QPoint(500, 380));
        pen.move({250, 200});
        pen.release({250, 200});
        QTest::touchEvent(&b.view, m_touch).release(0, QPoint(340, 300)).release(1, QPoint(500, 380));
        QTest::touchEvent(&b.view, m_touch).press(0, QPoint(300, 300)).press(1, QPoint(420, 340));
        QTest::touchEvent(&b.view, m_touch).move(0, QPoint(340, 300)).move(1, QPoint(500, 380));
        QTest::touchEvent(&b.view, m_touch).release(0, QPoint(340, 300)).release(1, QPoint(500, 380));
        QCOMPARE(b.canvas->view().center, v.center);
        QCOMPARE(b.canvas->view().zoom, v.zoom);
        QCOMPARE(log.take(), QStringLiteral("Draw:press Draw:release"));
        pen.proximity(false);
        QTest::touchEvent(&b.view, m_touch).press(0, QPoint(300, 300));
        QTest::touchEvent(&b.view, m_touch).release(0, QPoint(350, 300));
        QCOMPARE(log.take(), QString());
    }
    void fingerOnButtons() {
        TestBoard b;
        Log log;
        record(b, log);
        b.panel()->setVisible(true);
        QTest::touchEvent(&b.view, m_touch).press(0, QPoint(770, 30));
        QTest::touchEvent(&b.view, m_touch).release(0, QPoint(770, 30));
        QCOMPARE(b.panel()->property("clicks").toInt(), 1);
        QCOMPARE(log.take(), QString());
    }
};
WB_TEST_MAIN(T)
#include "test_touch_wheel.moc"
