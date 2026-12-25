#include "Recorder.h"
#include <QSignalSpy>
#include <QStyleHints>
using namespace wb;
using namespace wbtest;

// A mouse event as Windows makes it from a pen or a finger.
static void systemMouse(TestBoard& b, QEvent::Type t, QPointF p, Qt::MouseButton button = Qt::LeftButton) {
    QMouseEvent e(t, p, p, b.view.mapToGlobal(p), t == QEvent::MouseMove ? Qt::NoButton : button,
                  t == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::MouseButtons(button), Qt::NoModifier, Qt::MouseEventSynthesizedBySystem);
    e.setTimestamp(quint64(b.mouseTime += 5));
    QCoreApplication::sendEvent(&b.view, &e);
}

class T : public QObject {
    Q_OBJECT
private slots:
    void bothAtOnce() {
        TestBoard b;
        Log log;
        record(b, log);
        TabletSim pen(&b.view);
        // pen, mouse, and each inside the other
        pen.stroke({{100, 100}, {150, 150}});
        QCOMPARE(log.take(), QStringLiteral("Draw:press Draw:release"));
        b.mouseWindow(QEvent::MouseButtonPress, {500, 300});
        b.mouseWindow(QEvent::MouseButtonRelease, {500, 300});
        QCOMPARE(log.take(), QStringLiteral("Select:press Select:release"));
        pen.press({100, 100});
        b.mouseWindow(QEvent::MouseButtonPress, {500, 300});
        pen.move({120, 100});
        b.mouseWindow(QEvent::MouseMove, {510, 300});
        pen.release({120, 100});
        b.mouseWindow(QEvent::MouseButtonRelease, {510, 300});
        QCOMPARE(log.take(), QStringLiteral("Draw:press Select:press Draw:release Select:release"));
        b.mouseWindow(QEvent::MouseButtonPress, {500, 300});
        pen.press({100, 100});
        b.mouseWindow(QEvent::MouseButtonRelease, {500, 300});
        pen.release({100, 100});
        QCOMPARE(log.take(), QStringLiteral("Select:press Draw:press Select:release Draw:release"));
        // changing one leaves the other
        b.services.router->setTool(Device::Mouse, ToolId::Shape, {{QStringLiteral("shape"), QStringLiteral("line")}});
        QCOMPARE(b.services.router->tool(Device::Pen), ToolId::Draw);
        pen.press({100, 100});
        b.services.router->setTool(Device::Pen, ToolId::Arrow);      // while drawing: from the next press on
        QCOMPARE(b.services.router->tool(Device::Mouse), ToolId::Shape);
        pen.release({120, 100});
        QCOMPARE(log.take(), QStringLiteral("Draw:press Draw:release"));
        pen.stroke({{100, 100}, {150, 150}});
        b.mouseWindow(QEvent::MouseButtonPress, {500, 300});
        QCOMPARE(log.all.last().options.value(QStringLiteral("shape")).toString(), QStringLiteral("line"));
        b.mouseWindow(QEvent::MouseButtonRelease, {500, 300});
        QCOMPARE(log.take(), QStringLiteral("Arrow:press Arrow:release Shape:press Shape:release"));
    }
    void mouseHeldWhilePenHovers() {   // Qt adds the mouse's buttons to the pen's events
        TestBoard b;
        Log log;
        record(b, log);
        TabletSim pen(&b.view);
        QSignalSpy side(b.services.router, &IPointerRouter::penButtonSeen);
        b.mouseWindow(QEvent::MouseButtonPress, {500, 300});
        pen.hover({100, 100}, Qt::LeftButton);
        pen.hover({110, 100}, Qt::LeftButton);
        b.mouseWindow(QEvent::MouseButtonRelease, {500, 300});
        QCOMPARE(log.take(), QStringLiteral("Select:press Select:release"));
        b.mouseWindow(QEvent::MouseButtonPress, {500, 300}, Qt::MiddleButton);
        pen.hover({100, 100}, Qt::MiddleButton);
        b.mouseWindow(QEvent::MouseButtonRelease, {500, 300}, Qt::MiddleButton);
        QCOMPARE(log.take(), QStringLiteral("Pan:press Pan:release"));
        QCOMPARE(side.count(), 0);
    }
    void penArrivesOnce() {
        TestBoard b;
        Log log;
        record(b, log);
        b.panel()->setVisible(true);
        TabletSim pen(&b.view);
        pen.proximity(true);
        for (int i = 0; i < 20; ++i) {
            pen.press({100, 100});
            systemMouse(b, QEvent::MouseButtonPress, {100, 100});    // Windows' own copy
            pen.move({120, 110});
            systemMouse(b, QEvent::MouseMove, {120, 110});
            pen.release({120, 110});
            systemMouse(b, QEvent::MouseButtonRelease, {120, 110});
        }
        QCOMPARE(log.count(Phase::Press), 20);
        QCOMPARE(log.count(Phase::Release), 20);
        for (const auto& x : log.all) QVERIFY(x.tool == ToolId::Draw);
        log.all.clear();
        pen.move({130, 110}, 0.5);         // a pen that leaves reports this, without any button
        QCOMPARE(log.take(), QString());
        // On a button: exactly one click, nothing for the canvas, with and without Windows' copy.
        for (int i = 0; i < 10; ++i) {
            pen.press({770, 30});
            if (i % 2) systemMouse(b, QEvent::MouseButtonPress, {770, 30});
            pen.move({771, 30});
            pen.release({771, 30});
            if (i % 2) systemMouse(b, QEvent::MouseButtonRelease, {771, 30});
            QCOMPARE(b.panel()->property("clicks").toInt(), i + 1);
        }
        QCOMPARE(log.take(), QString());
        QCOMPARE(b.services.router->lastUiDevice(), Device::Pen);
        b.mouseWindow(QEvent::MouseButtonPress, {770, 30});
        b.mouseWindow(QEvent::MouseButtonRelease, {770, 30});
        QCOMPARE(b.services.router->lastUiDevice(), Device::Mouse);
        QCOMPARE(b.panel()->property("clicks").toInt(), 11);
    }
    void targetStaysUntilRelease() {
        TestBoard b;
        Log log;
        record(b, log);
        b.panel()->setVisible(true);
        TabletSim pen(&b.view);
        pen.stroke({{700, 30}, {770, 30}, {775, 30}});            // from the canvas over the panel
        QCOMPARE(log.take(), QStringLiteral("Draw:press Draw:release"));
        QCOMPARE(b.panel()->property("clicks").toInt(), 0);
        pen.stroke({{770, 30}, {600, 200}, {500, 200}});          // from the panel over the canvas
        QCOMPARE(log.take(), QString());
        b.mouseWindow(QEvent::MouseButtonPress, {770, 30});
        b.mouseWindow(QEvent::MouseMove, {600, 200});
        b.mouseWindow(QEvent::MouseButtonRelease, {600, 200});
        QCOMPARE(log.take(), QString());
    }
    void popupsCountAsInterface() {
        TestBoard b;
        Log log;
        record(b, log);
        QQmlComponent c(b.view.engine());
        c.setData("import QtQuick\nimport QtQuick.Controls.Basic\n"
                  "Popup { x: 300; y: 200; width: 200; height: 100; property int clicks: 0\n"
                  " contentItem: Button { onClicked: parent.parent.clicks++ } }", {});
        std::unique_ptr<QObject> popup(c.createWithInitialProperties({{QStringLiteral("parent"), QVariant::fromValue(b.view.rootObject())}}));
        QVERIFY2(popup, qPrintable(c.errorString()));
        TabletSim pen(&b.view);
        const auto open = [&](bool modal) {
            popup->setProperty("modal", modal);
            popup->setProperty("visible", true);
            QTRY_VERIFY(popup->property("opened").toBool());
        };
        open(false);
        pen.stroke({{400, 250}, {402, 250}});
        QCOMPARE(log.take(), QString());
        QVERIFY(popup->property("opened").toBool());
        pen.stroke({{100, 100}, {150, 120}});                    // draws, and closes the popup
        QCOMPARE(log.take(), QStringLiteral("Draw:press Draw:release"));
        QTRY_VERIFY(!popup->property("visible").toBool());
        open(false);
        b.mouseWindow(QEvent::MouseButtonPress, {100, 100});
        b.mouseWindow(QEvent::MouseButtonRelease, {100, 100});
        QCOMPARE(log.take(), QStringLiteral("Select:press Select:release"));
        QTRY_VERIFY(!popup->property("visible").toBool());
        open(true);
        pen.stroke({{100, 100}, {150, 120}});                    // only closes it
        QCOMPARE(log.take(), QString());
        QTRY_VERIFY(!popup->property("visible").toBool());
        pen.stroke({{100, 100}, {150, 120}});
        QCOMPARE(log.take(), QStringLiteral("Draw:press Draw:release"));
    }
    void doubleClicks() {
        TestBoard b;
        Log log;
        record(b, log);
        const auto clicks = [&] { QList<int> n; for (const auto& x : log.all) if (x.e.phase == Phase::Press) n << x.e.clicks; log.all.clear(); return n; };
        QTest::mouseDClick(&b.view, Qt::LeftButton, {}, {300, 300});
        QCOMPARE(clicks(), (QList<int>{1, 2}));
        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
        b.services.router->setTool(Device::Pen, ToolId::Select);
        TabletSim pen(&b.view);
        for (int i = 0; i < 3; ++i) { pen.press({200, 200}); pen.release({201, 200}); }
        QCOMPARE(clicks(), (QList<int>{1, 2, 1}));
        pen.advance(2000);
        pen.press({200, 200}); pen.release({201, 200});
        QCOMPARE(clicks(), (QList<int>{1}));
    }
    void switchesToWinTab() {
        TestBoard b;
        Log log;
        record(b, log);
        bool winTab = false, works = true;
        router(b).setInputSystem({[&] { return winTab; }, [&](bool on) { if (works) winTab = on; return works || !on; }});
        QSignalSpy message(b.services.router, &IPointerRouter::message);
        const auto stroke = [&](QPointF at) {
            systemMouse(b, QEvent::MouseButtonPress, at);
            systemMouse(b, QEvent::MouseMove, at + QPointF(20, 0));
            QVERIFY(!winTab);
            systemMouse(b, QEvent::MouseButtonRelease, at + QPointF(20, 0));
        };
        stroke({100, 100});                                        // the pen only as a mouse: still draws
        QCOMPARE(log.take(), QStringLiteral("Draw:press Draw:release"));
        QVERIFY(winTab);
        QVERIFY(b.services.router->tabletSeen());
        QCOMPARE(message.count(), 1);

        // With WinTab the driver moves the real cursor, unmarked.
        TabletSim pen(&b.view);
        pen.proximity(true);
        pen.hover({200, 200});
        b.mouseWindow(QEvent::MouseButtonPress, {201, 200});       // even before the pen's own event
        pen.press({201, 200});
        b.mouseWindow(QEvent::MouseMove, {230, 200});
        pen.move({260, 200});
        pen.release({260, 200});
        b.mouseWindow(QEvent::MouseButtonRelease, {260, 200});
        QCOMPARE(log.take(), QStringLiteral("Draw:press Draw:release"));
        b.mouseWindow(QEvent::MouseButtonPress, {500, 500});       // the mouse itself
        b.mouseWindow(QEvent::MouseButtonRelease, {500, 500});
        QCOMPARE(log.take(), QStringLiteral("Select:press Select:release"));
        b.panel()->setVisible(true);
        pen.hover({770, 30});
        b.mouseWindow(QEvent::MouseButtonPress, {770, 30});
        pen.press({770, 30});
        pen.release({770, 30});
        b.mouseWindow(QEvent::MouseButtonRelease, {770, 30});
        QCOMPARE(b.panel()->property("clicks").toInt(), 1);
        QCOMPARE(b.services.router->lastUiDevice(), Device::Pen);
        QCOMPARE(log.take(), QString());

        winTab = false; works = false;
        b.services.settings->setTabletInput(TabletInput::WinTab);
        QTRY_COMPARE(message.count(), 2);
        works = true;
        b.services.settings->setTabletInput(TabletInput::Automatic);
        b.services.settings->setTabletInput(TabletInput::WinTab);
        QVERIFY(winTab);
        b.services.settings->setTabletInput(TabletInput::WindowsInk);
        QVERIFY(!winTab);
        QCOMPARE(message.count(), 2);
    }
    void noCompression() {
        QVERIFY(!QCoreApplication::testAttribute(Qt::AA_CompressTabletEvents));
        TestBoard b;
        Log log;
        record(b, log);
        TabletSim pen(&b.view);
        QList<QPointF> path;
        for (int i = 0; i < 500; ++i) path << QPointF(100 + i * 0.7, 100.25);
        pen.stroke(path);
        QVERIFY(log.count(Phase::Move) + log.count(Phase::Press) >= 500);
        QCOMPARE(log.all.at(1).e.screen.y(), 100.25);
    }
    void detachAndAttach() {
        TestBoard b;
        b.services.router->setTool(Device::Mouse, ToolId::Draw);
        b.mouse(QEvent::MouseButtonPress, {0, 0});
        b.mouse(QEvent::MouseMove, {50, 0});
        b.services.router->attach(nullptr, nullptr);              // the board closes: the line stays
        QCOMPARE(b.doc().count(), 1);
        b.mouse(QEvent::MouseButtonRelease, {50, 0});
        b.services.router->attach(&b.view, b.context.get());
        QCOMPARE(b.services.router->tool(Device::Mouse), ToolId::Select);
        b.services.settings->setMouseTool(ToolId::Draw);
        QCOMPARE(b.services.router->tool(Device::Mouse), ToolId::Draw);
        b.drag({{0, 50}, {80, 50}});
        QCOMPARE(b.doc().count(), 2);
    }
};
WB_TEST_MAIN(T)
#include "test_routing.moc"
