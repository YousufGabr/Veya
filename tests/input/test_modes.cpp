#include "Recorder.h"
#include <QSignalSpy>
using namespace wb;
using namespace wbtest;
class T : public QObject {
    Q_OBJECT
private slots:
    void eraserEnd() {
        TestBoard b;
        Log log;
        record(b, log);
        TabletSim pen(&b.view);
        pen.stroke({{100, 100}, {150, 100}});
        pen.setEraser(true);
        pen.hover({100, 100});
        QCOMPARE(log.hovering(), ToolId::Erase);
        QVERIFY(log.all.last().e.device == Device::Eraser);
        pen.stroke({{100, 100}, {150, 100}});
        pen.setEraser(false);
        pen.stroke({{100, 100}, {150, 100}});
        QCOMPARE(log.take(), QStringLiteral("Draw:press Draw:release Erase:press Erase:release Draw:press Draw:release"));
        QCOMPARE(b.services.router->tool(Device::Pen), ToolId::Draw);
        QCOMPARE(b.services.router->tool(Device::Eraser), ToolId::Erase);
    }
    void sideButtons() {
        TestBoard b;
        Log log;
        record(b, log);
        b.services.settings->setPenButton1(PenAction::Select);
        b.services.settings->setPenButton2(PenAction::Erase);
        QSignalSpy seen(b.services.router, &IPointerRouter::penButtonSeen);
        TabletSim pen(&b.view);
        pen.proximity(true);
        // As Windows Ink reports it: the first button replaces the tip's button.
        pen.press({100, 100}, 0.5, Qt::RightButton);
        pen.move({120, 100});
        pen.release({120, 100});
        QCOMPARE(log.take(), QStringLiteral("Select:press Select:release"));
        QCOMPARE(seen.count(), 1);
        QCOMPARE(seen.last().first().toInt(), 1);
        pen.stroke({{100, 100}, {150, 100}});
        QCOMPARE(log.take(), QStringLiteral("Draw:press Draw:release"));
        // As WinTab reports it: while hovering already.
        pen.hover({100, 100}, Qt::MiddleButton);
        QCOMPARE(log.hovering(), ToolId::Erase);
        QCOMPARE(log.take(), QString());
        pen.press({100, 100}, 0.5, Qt::MiddleButton);
        pen.release({100, 100});
        QCOMPARE(log.take(), QStringLiteral("Erase:press Erase:release"));
        QCOMPARE(seen.count(), 2);
        QCOMPARE(seen.last().first().toInt(), 2);
        // Button let go before the pen is lifted, and pressed only while drawing: the press decides.
        pen.press({100, 100}, 0.5, Qt::RightButton);
        pen.press({110, 100}, 0.5, Qt::LeftButton);
        pen.move({150, 100});
        pen.release({150, 100});
        QCOMPARE(log.take(), QStringLiteral("Select:press Select:release"));
        pen.press({100, 100}, 0.5, Qt::LeftButton);
        pen.press({110, 100}, 0.5, Qt::RightButton);
        pen.release({110, 100});
        QCOMPARE(log.take(), QStringLiteral("Draw:press Draw:release"));
        // The button stays down after the pen is lifted.
        pen.press({100, 100}, 0.5, Qt::RightButton);
        pen.hover({100, 100}, Qt::RightButton);
        pen.hover({100, 100}, Qt::RightButton);
        pen.hover({100, 100}, Qt::RightButton);
        QCOMPARE(log.take(), QStringLiteral("Select:press Select:release"));
        pen.hover({100, 100});
        QCOMPARE(log.hovering(), ToolId::Draw);
        for (const auto& [a, tool] : {std::pair{PenAction::Pan, "Pan"}, {PenAction::Erase, "Erase"}, {PenAction::None, "Draw"}}) {
            b.services.settings->setPenButton1(a);
            log.all.clear();
            pen.press({100, 100}, 0.5, Qt::RightButton);
            pen.release({100, 100});
            QCOMPARE(log.take(), QStringLiteral("%1:press %1:release").arg(QLatin1String(tool)));
        }
    }
    void secondButtonAsMiddleClick() {
        TestBoard b;
        Log log;
        record(b, log);
        b.services.settings->setPenButton2(PenAction::Erase);
        QSignalSpy seen(b.services.router, &IPointerRouter::penButtonSeen);
        TabletSim pen(&b.view);
        pen.proximity(true);
        pen.hover({100, 100});
        b.mouseWindow(QEvent::MouseButtonPress, {102, 100}, Qt::MiddleButton);
        QCOMPARE(seen.count(), 1);
        QCOMPARE(seen.last().first().toInt(), 2);
        pen.stroke({{100, 100}, {120, 100}});
        b.mouseWindow(QEvent::MouseButtonRelease, {120, 100}, Qt::MiddleButton);
        QCOMPARE(log.take(), QStringLiteral("Erase:press Erase:release"));
        pen.stroke({{100, 100}, {120, 100}});
        QCOMPARE(log.take(), QStringLiteral("Draw:press Draw:release"));
        b.mouseWindow(QEvent::MouseButtonPress, {500, 400}, Qt::MiddleButton);     // the mouse's own, elsewhere
        b.mouseWindow(QEvent::MouseButtonRelease, {500, 400}, Qt::MiddleButton);
        QCOMPARE(log.take(), QStringLiteral("Pan:press Pan:release"));
        pen.proximity(false);
        b.mouseWindow(QEvent::MouseButtonPress, {120, 100}, Qt::MiddleButton);
        b.mouseWindow(QEvent::MouseButtonRelease, {120, 100}, Qt::MiddleButton);
        QCOMPARE(log.take(), QStringLiteral("Pan:press Pan:release"));
        QCOMPARE(seen.count(), 1);
    }
    void undoButton() {
        TestBoard b;
        b.services.settings->setPenButton1(PenAction::Undo);
        TabletSim pen(&b.view);
        for (int i = 0; i < 3; ++i) pen.stroke({b.at({-50, i * 20.0}), b.at({0, i * 20.0}), b.at({50, i * 20.0})});
        QCOMPARE(b.doc().count(), 3);
        pen.hover(b.at({0, 0}), Qt::RightButton);
        QCOMPARE(b.doc().count(), 2);
        pen.hover(b.at({1, 0}), Qt::RightButton);                 // once per press
        QCOMPARE(b.doc().count(), 2);
        pen.press(b.at({1, 0}), 0.5, Qt::RightButton);            // touching meanwhile does nothing
        pen.move(b.at({50, 50}));
        pen.release(b.at({50, 50}));
        QCOMPARE(b.doc().count(), 2);
        pen.press(b.at({0, 0}), 0.5, Qt::RightButton);            // both at once
        pen.release(b.at({0, 0}));
        QCOMPARE(b.doc().count(), 1);
        b.panel()->setVisible(true);
        pen.hover({770, 30}, Qt::RightButton);                    // not on the interface
        pen.hover({770, 30});
        QCOMPARE(b.doc().count(), 1);
    }
    void space() {
        TestBoard b;
        Log log;
        record(b, log);
        TabletSim pen(&b.view);
        pen.hover({100, 100});
        key(b, QEvent::KeyPress, Qt::Key_Space);
        QCOMPARE(log.hovering(), ToolId::Pan);                    // at once
        key(b, QEvent::KeyPress, Qt::Key_Space, {}, true);
        log.all.clear();
        pen.stroke({{100, 100}, {150, 100}});
        b.mouseWindow(QEvent::MouseButtonPress, {500, 300});
        key(b, QEvent::KeyRelease, Qt::Key_Space);                // released during the drag: keeps panning
        b.mouseWindow(QEvent::MouseMove, {520, 300});
        b.mouseWindow(QEvent::MouseButtonRelease, {520, 300});
        QCOMPARE(log.take(), QStringLiteral("Pan:press Pan:release Pan:press Pan:release"));
        pen.setEraser(true);
        key(b, QEvent::KeyPress, Qt::Key_Space);                  // highest priority, also over eraser and button
        pen.press({100, 100}, 0.5, Qt::RightButton);
        pen.release({100, 100});
        pen.setEraser(false);
        pen.press({100, 100}, 0.5, Qt::RightButton);
        pen.release({100, 100});
        key(b, QEvent::KeyRelease, Qt::Key_Space);
        QCOMPARE(log.take(), QStringLiteral("Pan:press Pan:release Pan:press Pan:release"));
        pen.press({100, 100});
        key(b, QEvent::KeyPress, Qt::Key_Space);                  // during a stroke: waits
        pen.move({120, 100});
        pen.release({120, 100});
        pen.stroke({{100, 100}, {150, 100}});
        key(b, QEvent::KeyRelease, Qt::Key_Space);
        pen.stroke({{100, 100}, {150, 100}});
        QCOMPARE(log.take(), QStringLiteral("Draw:press Draw:release Pan:press Pan:release Draw:press Draw:release"));
        key(b, QEvent::KeyPress, Qt::Key_Space, Qt::ControlModifier);
        pen.stroke({{100, 100}, {150, 100}});
        QCOMPARE(log.take(), QStringLiteral("Draw:press Draw:release"));
        key(b, QEvent::KeyPress, Qt::Key_Space);                  // focus lost while held
        QFocusEvent out(QEvent::FocusOut);
        QCoreApplication::sendEvent(&b.view, &out);
        pen.stroke({{100, 100}, {150, 100}});
        QCOMPARE(log.take(), QStringLiteral("Draw:press Draw:release"));
    }
    void spaceWhileTyping() {
        TestBoard b;
        Log log;
        record(b, log);
        QQmlComponent c(b.view.engine());
        c.setData("import QtQuick\nTextInput { width: 100; height: 20 }", {});
        auto* input = qobject_cast<QQuickItem*>(c.create());
        QVERIFY(input);
        input->setParent(b.view.rootObject());
        input->setParentItem(b.view.rootObject());
        QVERIFY(input->flags() & QQuickItem::ItemAcceptsInputMethod);
        input->setFocus(true);
        QFocusEvent in(QEvent::FocusIn);                          // the test window never gets the real focus
        QCoreApplication::sendEvent(&b.view, &in);
        QCOMPARE(b.view.activeFocusItem(), input);
        key(b, QEvent::KeyPress, Qt::Key_Space);
        QCOMPARE(input->property("text").toString(), QStringLiteral(" "));
        b.mouseWindow(QEvent::MouseButtonPress, {500, 300});
        b.mouseWindow(QEvent::MouseButtonRelease, {500, 300});
        QCOMPARE(log.take(), QStringLiteral("Select:press Select:release"));
    }
    void hoveringToolIsCancelled() {
        // The eraser's circle must not stay when another tool or the interface takes over.
        TestBoard b;
        struct Circle final : ITool {
            explicit Circle(bool& s) : shown(s) {}
            void event(const PointerEvent&, ToolContext&) override { shown = true; }
            void cancel(ToolContext&) override { shown = false; }
            QCursor cursor() const override { return Qt::BlankCursor; }
            bool& shown;
        };
        bool shown = false;
        b.services.tools[ToolId::Erase] = [&] { return std::make_unique<Circle>(shown); };
        b.panel()->setVisible(true);
        TabletSim pen(&b.view);
        pen.proximity(true);
        pen.setEraser(true);
        const auto on = [&] { pen.hover({100, 100}); QVERIFY(shown); QCOMPARE(b.canvas->item()->cursor().shape(), Qt::BlankCursor); };
        on(); pen.hover({770, 30}); QVERIFY(!shown);
        QCOMPARE(b.canvas->item()->cursor().shape(), Qt::ArrowCursor);
        on(); b.mouseWindow(QEvent::MouseMove, {400, 400}, Qt::NoButton); QVERIFY(!shown);
        on(); b.mouseWindow(QEvent::MouseButtonPress, {400, 400}); QVERIFY(!shown); b.mouseWindow(QEvent::MouseButtonRelease, {400, 400});
        on(); key(b, QEvent::KeyPress, Qt::Key_Space); QVERIFY(!shown); key(b, QEvent::KeyRelease, Qt::Key_Space); QVERIFY(shown);
        on(); pen.stroke({{100, 100}, {120, 100}}); QVERIFY(shown); pen.proximity(false); QVERIFY(!shown);
        on(); b.services.router->attach(nullptr, nullptr); QVERIFY(!shown);
        b.services.router->attach(&b.view, b.context.get());
        b.services.router->setTool(Device::Mouse, ToolId::Erase);
        b.mouseWindow(QEvent::MouseMove, {400, 400}, Qt::NoButton); QVERIFY(shown);
        b.services.router->setTool(Device::Mouse, ToolId::Draw); QVERIFY(!shown);
    }
};
WB_TEST_MAIN(T)
#include "test_modes.moc"
