#include "TestBoard.h"
#include <QSignalSpy>
using namespace wb;
class T : public QObject {
    Q_OBJECT
private slots:
    void mouseDraws() {
        wbtest::TestBoard b;
        QCOMPARE(b.services.router->tool(Device::Mouse), ToolId::Select);
        QCOMPARE(b.services.router->tool(Device::Pen), ToolId::Draw);
        QSignalSpy changed(b.services.router, &IPointerRouter::toolChanged);
        b.services.router->setTool(Device::Mouse, ToolId::Draw);
        QCOMPARE(changed.count(), 1);
        QList<QPointF> path;
        for (int i = 0; i < 30; ++i) path << QPointF(i * 6 - 90, i * 2);
        b.drag(path);
        QCOMPARE(b.doc().count(), 1);
        QCOMPARE(b.doc().inOrder().first()->type(), ObjectType::Stroke);
        QVERIFY(std::abs(worldBounds(*b.doc().inOrder().first()).width() - 177) < 12);
        b.doc().undo();
        QCOMPARE(b.doc().count(), 0);
        b.mouse(QEvent::MouseButtonPress, {0, 0});
        b.mouse(QEvent::MouseMove, {50, 0});
        QVERIFY(b.services.router->cancelGesture());
        QVERIFY(!b.services.router->cancelGesture());
        b.mouse(QEvent::MouseButtonRelease, {50, 0});
        QCOMPARE(b.doc().count(), 0);
    }
    void panelsAreNotTheCanvas() {
        wbtest::TestBoard b;
        b.services.router->setTool(Device::Mouse, ToolId::Draw);
        b.panel()->setVisible(true);
        b.mouseWindow(QEvent::MouseButtonPress, {780, 20});
        b.mouseWindow(QEvent::MouseButtonRelease, {780, 20});
        QCOMPARE(b.panel()->property("clicks").toInt(), 1);
        QCOMPARE(b.doc().count(), 0);
        QCOMPARE(b.services.router->lastUiDevice(), Device::Mouse);
    }
    void otherButtonsPan_data() {
        QTest::addColumn<Qt::MouseButton>("button");
        QTest::newRow("middle") << Qt::MiddleButton;
        QTest::newRow("right") << Qt::RightButton;
    }
    void otherButtonsPan() {
        QFETCH(Qt::MouseButton, button);
        wbtest::TestBoard b;
        b.services.router->setTool(Device::Mouse, ToolId::Draw);
        b.mouseWindow(QEvent::MouseButtonPress, {400, 300}, button);
        b.mouseWindow(QEvent::MouseMove, {450, 320}, button);
        b.mouseWindow(QEvent::MouseMove, {500, 340}, button);
        b.mouseWindow(QEvent::MouseButtonRelease, {500, 340}, button);
        QCOMPARE(b.canvas->view().center, QPointF(-100, -40));
        QCOMPARE(b.doc().count(), 0);
        b.mouseWindow(QEvent::MouseButtonPress, {400, 300}, button);      // a click alone changes nothing
        b.mouseWindow(QEvent::MouseButtonRelease, {400, 300}, button);
        QCOMPARE(b.canvas->view().center, QPointF(-100, -40));
        QCOMPARE(b.services.router->tool(Device::Mouse), ToolId::Draw);
    }
#ifdef WB_REAL_INPUT
    void penDrawsWhileMouseSelects() {
        wbtest::TestBoard b;
        wbtest::TabletSim pen(&b.view);
        pen.proximity(true);
        QList<QPointF> path;
        for (int i = 0; i < 40; ++i) path << b.at({i * 5.0 - 100, 0});
        pen.stroke(path, 0.1, 0.9);
        QVERIFY(b.services.router->tabletSeen());
        QCOMPARE(b.doc().count(), 1);
        const auto* s = b.doc().inOrder().first()->as<StrokeData>();
        QVERIFY(s && s->points.last().pressure > s->points.first().pressure + 0.3f);
        QCOMPARE(b.services.router->tool(Device::Mouse), ToolId::Select);
        b.mouse(QEvent::MouseButtonPress, {0, 0});
        b.mouse(QEvent::MouseButtonRelease, {0, 0});
        QCOMPARE(b.selection.ids().size(), 1);
        QCOMPARE(b.doc().count(), 1);
        pen.setEraser(true);
        pen.stroke({b.at({0, -40}), b.at({0, 0}), b.at({0, 40})});
        QVERIFY(b.doc().canUndo());
        b.doc().undo();
        QCOMPARE(b.doc().count(), 1);
    }
#endif
};
WB_TEST_MAIN(T)
#include "test_input.moc"
