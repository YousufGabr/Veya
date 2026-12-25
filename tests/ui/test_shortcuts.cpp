// Every shortcut does its work, and none works while typing.
#include "KeyMap.h"
#include "TabletSim.h"
#include "UiTest.h"
using namespace wbtest;

class T : public QObject {
    Q_OBJECT
    static BoardSnapshot board() {
        BoardSnapshot s = emptyBoard();
        s.objects = {shape(ShapeKind::Polygon, {-150, 0}, {100, 80}), shape(ShapeKind::Ellipse, {150, 0}, {100, 80}), textBox({0, 150}, "Text")};
        return s;
    }
private slots:
    void all() {
        constexpr auto C = Qt::ControlModifier, A = Qt::AltModifier, S = Qt::ShiftModifier;
        UiTest t;
        QVERIFY(t.openBoard(board()));
        QSet<QString> done;
        const auto tool = [&] { return t.router->tool(Device::Mouse); };
        const ObjectId a = t.doc().inOrder()[0]->id;
        const auto count = [&] { return t.doc().count(); };
        const auto& all = shortcutTable();
        QCOMPARE(all.size(), 24);

        t.key(Qt::Key_A, C); QCOMPARE(t.selection().ids().size(), 3); done << "selectAll";
        t.key(Qt::Key_Escape); QVERIFY(t.selection().isEmpty());
        t.selection().set({a});
        t.key(Qt::Key_C, C); t.key(Qt::Key_V, C); QCOMPARE(count(), 4); done << "copy" << "paste";
        t.key(Qt::Key_Z, C); QCOMPARE(count(), 3); done << "undo";
        t.key(Qt::Key_Y, C); QCOMPARE(count(), 4);
        t.key(Qt::Key_Z, C); t.key(Qt::Key_Z, C | S); QCOMPARE(count(), 4); done << "redo";
        t.key(Qt::Key_Z, C);
        t.selection().set({a});
        t.key(Qt::Key_D, C); QCOMPARE(count(), 4); done << "duplicate";
        t.key(Qt::Key_X, C); QCOMPARE(count(), 3); done << "cut";
        t.selection().set({a});
        t.key(Qt::Key_Delete); QCOMPARE(count(), 2);
        t.key(Qt::Key_Z, C); QCOMPARE(count(), 3);

        // text formats for a selected text; nothing for a shape
        t.selection().set({a});
        t.key(Qt::Key_B, C); QVERIFY(t.text->applied.isEmpty());
        t.selection().set({t.doc().inOrder()[2]->id});
        t.key(Qt::Key_B, C); QCOMPARE(t.text->applied.last(), QVariantMap({{"bold", true}}));
        t.key(Qt::Key_B, C); QCOMPARE(t.text->applied.last(), QVariantMap({{"bold", false}}));
        t.key(Qt::Key_I, C); QCOMPARE(t.text->applied.last(), QVariantMap({{"italic", true}}));
        t.key(Qt::Key_U, C); QCOMPARE(t.text->applied.last(), QVariantMap({{"underline", true}}));
        done << "bold" << "italic" << "underline";

        // tools
        t.key(Qt::Key_W, A); QCOMPARE(tool(), ToolId::Draw); QVERIFY(t.router->context->pen.texture != Texture::Highlighter);
        t.key(Qt::Key_2); QCOMPARE(t.router->context->pen.id, t.session()->pens()[1].id); done << "pen";
        t.key(Qt::Key_1); QCOMPARE(t.router->context->pen.id, t.session()->pens()[1].id);   // only right after Alt+W
        t.key(Qt::Key_H, A); QCOMPARE(int(t.router->context->pen.texture), int(Texture::Highlighter)); done << "highlighter";
        t.key(Qt::Key_X, A); QCOMPARE(tool(), ToolId::Erase); done << "eraser";
        t.key(Qt::Key_W, A); QCOMPARE(t.router->context->pen.id, t.session()->pens()[1].id);  // the last pen, no highlighter
        t.key(Qt::Key_1, A); QCOMPARE(t.router->context->pen.id, t.session()->pens()[0].id);  // Alt still held
        t.key(Qt::Key_A, A); QCOMPARE(tool(), ToolId::Arrow); QVERIFY(!t.router->toolOptions(Device::Mouse).value("double").toBool()); done << "arrow";
        t.key(Qt::Key_A, A | S); QVERIFY(t.router->toolOptions(Device::Mouse).value("double").toBool()); done << "doubleArrow";
        t.key(Qt::Key_S, A); QCOMPARE(tool(), ToolId::Select); done << "select";

        // view
        t.canvas()->setView({{0, 0}, 1}, false);
        t.key(Qt::Key_Plus, A); QVERIFY(t.canvas()->view().zoom > 1.2);
        t.key(Qt::Key_0, C); QTRY_COMPARE(t.canvas()->view().zoom, 1.0);
        t.key(Qt::Key_Equal, A); QVERIFY(t.canvas()->view().zoom > 1.2);       // the same key without Shift
        t.key(Qt::Key_0, C); QTRY_COMPARE(t.canvas()->view().zoom, 1.0);
        t.key(Qt::Key_Minus, A); QVERIFY(t.canvas()->view().zoom < 0.9);
        t.key(Qt::Key_0, C); QTRY_COMPARE(t.canvas()->view().zoom, 1.0);
        done << "zoomIn" << "zoomOut" << "zoom100";
        t.selection().clear();
        t.key(Qt::Key_Right); QVERIFY(t.canvas()->view().center.x() > 0);
        t.key(Qt::Key_Down); QVERIFY(t.canvas()->view().center.y() > 0);
        t.key(Qt::Key_Up, S); QVERIFY(t.canvas()->view().zoom > 1);
        t.key(Qt::Key_Down, S); QVERIFY(qAbs(t.canvas()->view().zoom - 1) < 1e-6);

        // selected object
        t.selection().set({a});
        const auto obj = [&] { return t.doc().object(a); };
        const QPointF origin = obj()->origin;
        t.key(Qt::Key_Right); QCOMPARE(obj()->origin, origin + QPointF(1, 0));
        t.key(Qt::Key_Up, C); QCOMPARE(obj()->origin, origin + QPointF(1, -10));
        const double w = worldBounds(*obj()).width();
        t.key(Qt::Key_Right, S); QVERIFY(worldBounds(*obj()).width() > w + 1);
        t.key(Qt::Key_Left, S); QVERIFY(qAbs(worldBounds(*obj()).width() - w) < 0.5);
        t.key(Qt::Key_Right, A); QCOMPARE(obj()->rotation, 15.0); done << "rotateRight";
        t.key(Qt::Key_Left, A); QVERIFY(qAbs(obj()->rotation) < 1e-9); done << "rotateLeft";
        t.key(Qt::Key_BracketRight, C | S); QCOMPARE(t.doc().inOrder().last()->id, a); done << "toFront";
        t.key(Qt::Key_BraceLeft, C | S); QCOMPARE(t.doc().inOrder().first()->id, a); done << "toBack";
        t.key(Qt::Key_E, C); t.settle(); QVERIFY(t.opened("exportDialog")); done << "export";
        // a dialog blocks them
        t.key(Qt::Key_A, C); QCOMPARE(t.selection().ids().size(), 1);
        t.key(Qt::Key_Delete); QCOMPARE(count(), 3);
        t.key(Qt::Key_Escape); t.settle(); QVERIFY(!t.opened("exportDialog"));
        QCOMPARE(t.selection().ids().size(), 1);          // that Esc was for the dialog

        for (const auto& d : all) QVERIFY2(done.contains(QString(d.id)), d.id);
        NO_WARNINGS;
    }
    // Sends every shortcut and plain key; the board must stay exactly as it is.
    void nothingWhileTyping_data() {
        QTest::addColumn<int>("where");
        QTest::newRow("title") << 0;
        QTest::newRow("pen name") << 1;
        QTest::newRow("text on the board") << 2;
        QTest::newRow("hex code") << 3;
    }
    void nothingWhileTyping() {
        QFETCH(int, where);
        UiTest t;
        QVERIFY(t.openBoard(board()));
        t.selection().set({t.doc().inOrder()[0]->id});
        t.text->begin(t.doc().inOrder()[2]->id);
        t.text->commit();
        QVERIFY(t.canvas());
        if (where == 0) { QVERIFY(t.click("title")); }
        if (where == 1) { QVERIFY(t.click("pen-0")); QVERIFY(t.click("pen-0")); t.selection().set({t.doc().inOrder()[0]->id}); QVERIFY(t.click("penName")); }
        if (where == 3) { t.settle(); QVERIFY(t.click("selColor")); QVERIFY(t.click("hexField")); }
        if (where == 2) t.text->begin(t.doc().inOrder()[2]->id);
        const auto state = [&] {
            QByteArray b;
            for (const auto& o : t.doc().inOrder()) b += encodeObject(*o);
            const Viewport v = t.canvas()->view();
            return QStringLiteral("%1 %2 %3 %4 %5 %6").arg(QString(b.toHex())).arg(t.selection().ids().size()).arg(int(t.router->tool(Device::Mouse)))
                .arg(v.zoom).arg(v.center.x()).arg(v.center.y());
        };
        const QString before = state();
        for (const auto& d : shortcutTable()) for (const QKeyCombination k : d.keys) {
            t.key(k.key(), k.keyboardModifiers());
            QVERIFY2(state() == before, d.id);
            QVERIFY2(!t.opened("exportDialog"), d.id);
        }
        for (const int k : {Qt::Key_Left, Qt::Key_Right, Qt::Key_Up, Qt::Key_Down, Qt::Key_Delete, Qt::Key_1, Qt::Key_0}) {
            t.key(k);
            t.key(k, Qt::ShiftModifier);
            QVERIFY2(state() == before, qPrintable(QKeySequence(k).toString()));
        }
        // Only the formats reach text being written on the board.
        QCOMPARE(t.text->applied.size(), where == 2 ? 3 : 0);
        if (where == 2) { t.key(Qt::Key_Escape); QVERIFY(!t.text->active()); QCOMPARE(t.selection().ids().size(), 1); }
        NO_WARNINGS;
    }
    void escStopsAGestureFirst() {
        UiTest t;
        QVERIFY(t.openBoard(board()));
        const ObjectId a = t.doc().inOrder()[0]->id;
        t.canvas()->setView({{0, 0}, 1}, false);
        t.selection().set({a});
        const QPointF origin = t.doc().object(a)->origin;
        const QPoint p = t.canvas()->toScreen(origin + QPointF(30, -40)).toPoint();
        QTest::mousePress(t.window, Qt::LeftButton, {}, p);
        QTest::mouseMove(t.window, p + QPoint(60, 40));
        t.text->begin(t.doc().inOrder()[2]->id);                 // even then only the gesture ends
        t.key(Qt::Key_Escape);
        QVERIFY(t.text->active());
        QTest::mouseRelease(t.window, Qt::LeftButton, {}, p + QPoint(60, 40));
        QCOMPARE(t.doc().object(a)->origin, origin);
        t.key(Qt::Key_Escape);
        QVERIFY(!t.text->active());
        QVERIFY(!t.selection().isEmpty());
        t.key(Qt::Key_Escape);
        QVERIFY(t.selection().isEmpty());
        NO_WARNINGS;
    }
    void escLeavesPlacingTools() {
        UiTest t;
        QVERIFY(t.openBoard(board()));
        t.router->setSeen();
        for (const ToolId tool : {ToolId::Emoji, ToolId::Note, ToolId::Text, ToolId::Shape, ToolId::Arrow}) {
            t.router->setTool(Device::Mouse, tool, {});
            t.router->setTool(Device::Pen, tool, {});
            t.key(Qt::Key_Escape);
            QCOMPARE(t.router->tool(Device::Mouse), ToolId::Select);
            QCOMPARE(t.router->tool(Device::Pen), ToolId::Draw);
        }
        t.router->setTool(Device::Mouse, ToolId::Erase, {});     // the others stay
        t.key(Qt::Key_Escape);
        QCOMPARE(t.router->tool(Device::Mouse), ToolId::Erase);
        NO_WARNINGS;
    }
    void pasteAtThePointer() {
        UiTest t;
        QVERIFY(t.openBoard(board()));
        t.canvas()->setView({{0, 0}, 1}, false);
        t.selection().set({t.doc().inOrder()[0]->id});
        t.key(Qt::Key_C, Qt::ControlModifier);
        const auto pasted = [&] { return t.doc().object(*t.selection().ids().begin())->origin; };
        const auto close = [](QPointF a, QPointF b) { return (a - b).manhattanLength() < 2; };
        QTest::mouseMove(t.window, QPoint(200, 200));
        t.key(Qt::Key_V, Qt::ControlModifier);
        QVERIFY(close(pasted(), t.canvas()->toBoard({200, 200})));
        QTest::mouseMove(t.window, t.rect(t.find("undo")).center().toPoint());   // over a panel: the middle of the view
        t.key(Qt::Key_V, Qt::ControlModifier);
        QVERIFY(close(pasted(), {0, 0}));
        NO_WARNINGS;
    }
    void penIsMeantWhenItWasUsedLast() {
        UiTest t;
        QVERIFY(t.openBoard(board()));
        t.router->setSeen();
        TabletSim pen(t.window);
        pen.proximity(true);
        pen.stroke({{300, 300}, {340, 300}});
        t.key(Qt::Key_X, Qt::AltModifier);
        QCOMPARE(t.router->tool(Device::Pen), ToolId::Erase);
        QCOMPARE(t.router->tool(Device::Mouse), ToolId::Select);
        NO_WARNINGS;
    }
    void otherKeyboards() {
        // Arabic layout, the key where Z is: Qt reports the Arabic letter, Windows the key's position.
        QKeyEvent z(QEvent::KeyPress, 0x0626, Qt::ControlModifier, 44, 'Z', 0);
        QVERIFY(findShortcut(z));
        QCOMPARE(QByteArray(findShortcut(z)->id), QByteArray("undo"));
        QKeyEvent plain(QEvent::KeyPress, 0x0626, Qt::NoModifier, 44, 'Z', 0);
        QVERIFY(!findShortcut(plain));
    }
};
WB_TEST_MAIN(T)
#include "test_shortcuts.moc"
