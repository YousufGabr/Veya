#include "EditorBoard.h"
#include <QElapsedTimer>
#include <QMimeData>
using namespace wb;
class T : public QObject {
    Q_OBJECT
private slots:
    void clickTypeAndLeave() {
        EditorBoard b;
        b.services.router->setTool(Device::Mouse, ToolId::Text);
        b.click({50, 40});
        QVERIFY(b.editing->active());
        QVERIFY(b.edit->hasActiveFocus());
        QCOMPARE(b.services.router->tool(Device::Mouse), ToolId::Select);   // one text, then the selection tool again
        QCOMPARE(b.d().count(), 1);
        b.type(QStringLiteral("Hello\nyou"));
        QCOMPARE(b.edit->property("text").toString(), QStringLiteral("Hello\nyou"));
        b.click({-200, -200});                             // only ends editing
        QVERIFY(!b.editing->active());
        QCOMPARE(b.d().count(), 1);
        QCOMPARE(b.text(b.only()), QStringLiteral("Hello\nyou"));
        const QRectF r = worldBounds(*b.only());
        QVERIFY(std::abs(r.left() - 50) < 0.01 && r.width() > 30);
        QVERIFY(r.top() < 40 && r.top() > 20);
        QVERIFY(b.selection.isEmpty());
        b.d().undo();                                      // one step for everything
        QCOMPARE(b.d().count(), 0);
        QVERIFY(!b.d().canUndo());
        b.d().redo();
        QCOMPARE(b.text(b.only()), QStringLiteral("Hello\nyou"));
    }
    void emptyTextLeavesNothing() {
        EditorBoard b;
        b.services.router->setTool(Device::Mouse, ToolId::Text);
        b.click({0, 0});
        b.type(QStringLiteral("  "));
        b.press(Qt::Key_Escape);
        QVERIFY(!b.editing->active());
        QCOMPARE(b.d().count(), 0);
        QVERIFY(!b.d().canUndo());
        b.services.router->setTool(Device::Mouse, ToolId::Text);
        b.click({0, 0});                                   // existing text, emptied
        b.type(QStringLiteral("ab"));
        b.press(Qt::Key_Escape);
        b.editing->begin(b.only()->id);
        b.press(Qt::Key_Backspace); b.press(Qt::Key_Backspace);
        b.press(Qt::Key_Escape);
        QCOMPARE(b.d().count(), 0);
        b.d().undo();
        QCOMPARE(b.text(b.only()), QStringLiteral("ab"));
    }
    void dragGivesFixedWidth() {
        EditorBoard b;
        b.services.router->setTool(Device::Mouse, ToolId::Text);
        b.drag({{-100, -50}, {0, 0}, {60, 30}});
        QVERIFY(b.editing->active());
        b.type(QStringLiteral("several words that need more than a single line of text"));
        b.editing->commit();
        const auto* t = b.only()->as<TextBoxData>();
        QCOMPARE(t->width, 160.f);
        QVERIFY(!t->autoWidth && t->height > 50);
        QVERIFY(QLineF(worldBounds(*b.only()).topLeft(), QPointF(-100, -50)).length() < 0.01);
    }
    void clickOnTextEditsIt() {
        EditorBoard b;
        const auto o = wbtest::textBox({0, 0}, QStringLiteral("Existing"));
        b.d().apply({{}, {{nullptr, o}}, {}, {}});
        b.services.router->setTool(Device::Mouse, ToolId::Text);
        b.click(worldBounds(*o).topLeft() + QPointF(1, 10));
        QCOMPARE(b.editing->current(), o->id);
        QCOMPARE(b.edit->property("cursorPosition").toInt(), 0);
        b.press(Qt::Key_Escape);
        QCOMPARE(b.d().count(), 1);
        QCOMPARE(b.d().object(o->id)->revision, 1u);        // nothing changed, no step
    }
    void boldInTheMiddle() {
        EditorBoard b;
        const auto o = wbtest::textBox({0, 0}, QStringLiteral("whiteboard"));
        b.d().apply({{}, {{nullptr, o}}, {}, {}});
        b.editing->begin(o->id);
        b.select(4, 6);
        QVERIFY(!b.editing->currentFormat().bold);
        b.press(Qt::Key_B, Qt::ControlModifier);
        QVERIFY(b.overridden);
        QVERIFY(b.editing->currentFormat().bold);
        b.editing->commit();
        const auto& r = b.d().object(o->id)->as<TextBoxData>()->runs;
        QCOMPARE(r.size(), 3);
        QCOMPARE(r[0].text, QStringLiteral("whit")); QCOMPARE(r[1].text, QStringLiteral("eb")); QCOMPARE(r[2].text, QStringLiteral("oard"));
        TextRun x = r[1]; x.bold = false; x.text = r[0].text;
        QVERIFY(!r[0].bold && r[1].bold && !r[2].bold && x == r[0]);
        TextRun y = r[2]; y.text = r[0].text;
        QCOMPARE(y, r[0]);
    }
    void formatForNextCharacter() {
        EditorBoard b;
        b.services.router->setTool(Device::Mouse, ToolId::Text);
        b.click({0, 0});
        b.editing->applyFormat({{QStringLiteral("size"), 40}});
        QCOMPARE(b.editing->currentFormat().size, 40.f);
        b.type(QStringLiteral("ab"));
        b.press(Qt::Key_I, Qt::ControlModifier);
        QVERIFY(b.editing->currentFormat().italic);
        b.type(QStringLiteral("cd"));
        b.press(Qt::Key_I, Qt::ControlModifier);
        b.type(QStringLiteral("e"));
        auto r = *runsOf(*b.d().inOrder().first());
        b.editing->save();
        r = *runsOf(*b.d().inOrder().first());
        QCOMPARE(r.size(), 3);
        QCOMPARE(r[0].text + u'|' + r[1].text + u'|' + r[2].text, QStringLiteral("ab|cd|e"));
        QVERIFY(r[1].italic && !r[0].italic && !r[2].italic && r[0].size == 40 && r[2].size == 40);
        for (int i = 0; i < 5; ++i) b.press(Qt::Key_Backspace);
        b.type(QStringLiteral("z"));                       // format survives deleting everything
        b.editing->commit();
        QCOMPARE(runsOf(*b.only())->first().size, 40.f);
        b.click({100, 100});                               // and is used for the next text
        b.type(QStringLiteral("n"));
        b.editing->commit();
        QCOMPARE(runsOf(*b.d().inOrder().last())->first().size, 40.f);
    }
    void mixedFormats() {
        EditorBoard b;
        Object o;
        o.data = TextBoxData{300, 30, {TextRun{QStringLiteral("ab"), QStringLiteral("Arial"), 20, true, false, false, 0xff000000},
                                       TextRun{QStringLiteral("cd"), QStringLiteral("Segoe UI"), 30, false, false, false, 0xffff0000}}, false};
        const auto p = makeObject(o);
        b.d().apply({{}, {{nullptr, p}}, {}, {}});
        b.selection.set({p->id});
        TextRun f = b.editing->currentFormat();
        QVERIFY(f.family.isEmpty() && f.size == 0 && f.color == 0 && !f.bold);
        b.editing->applyFormat({{QStringLiteral("size"), 60}, {QStringLiteral("color"), 0xff00aa00u}});   // whole selection
        QCOMPARE(b.editing->currentFormat().size, 60.f);
        const auto now = b.d().object(p->id);
        QVERIFY(now->as<TextBoxData>()->height > 70);
        QVERIFY(std::abs(worldBounds(*now).top() - worldBounds(*p).top()) < 0.01);
        b.d().undo();
        QCOMPARE(*runsOf(*b.d().object(p->id)), *runsOf(*p));
        b.editing->begin(p->id);
        b.select(0, 2);
        QCOMPARE(b.editing->currentFormat().family, QStringLiteral("Arial"));
        b.select(1, 3);
        QVERIFY(b.editing->currentFormat().family.isEmpty());
    }
    void undoWhileTyping() {
        EditorBoard b;
        b.services.router->setTool(Device::Mouse, ToolId::Text);
        b.click({0, 0});
        b.type(QStringLiteral("abc"));
        b.press(Qt::Key_Z, Qt::ControlModifier);
        QVERIFY(b.overridden);
        QVERIFY(b.editing->active());
        QVERIFY(b.edit->property("text").toString().size() < 3);
        b.press(Qt::Key_Y, Qt::ControlModifier);
        QCOMPARE(b.edit->property("text").toString(), QStringLiteral("abc"));
        QCOMPARE(b.d().count(), 1);
        for (int i = 0; i < 5; ++i) b.press(Qt::Key_Z, Qt::ControlModifier);
        QVERIFY(b.editing->active());                      // never reaches into the board
        b.type(QStringLiteral("x"));
        b.d().undo();                                      // the toolbar's undo
        QVERIFY(!b.editing->active());
        QCOMPARE(b.d().count(), 0);
        b.type(QStringLiteral("y"));                       // goes nowhere
        QCOMPARE(b.d().count(), 0);
    }
    void nothingLostAfterThreeSeconds() {                  // replays the board's changes, as storage does
        EditorBoard b;
        QHash<ObjectId, QByteArray> disk;
        connect(&b.d(), &Document::changed, &b.view, [&](const Command& c) {
            for (const auto& x : c.changes) if (x.after) disk[x.after->id] = encodeObject(*x.after); else disk.remove(x.before->id);
        });
        const auto stored = [&] { return disk.size() == 1 ? plainText(*runsOf(**decodeObject(*disk.begin()).value)) : QString(); };
        b.services.router->setTool(Device::Mouse, ToolId::Note);
        b.click({0, 0});
        const QString text = QStringLiteral("Everything written here must survive");
        b.type(text);
        QTest::qWait(3000);
        QVERIFY(b.editing->active());
        QCOMPARE(stored(), text);
        b.type(QStringLiteral("!"));
        QWindowSystemInterface::handleFocusWindowChanged(nullptr);     // focus lost: at once
        QCoreApplication::processEvents();
        QCOMPARE(stored(), text + u'!');
        QVERIFY(b.editing->active());
        b.editing->commit();
        b.d().undo();
        QVERIFY(!b.d().canUndo() && b.d().count() == 0);
    }
    void noteGrows() {
        EditorBoard b;
        b.services.router->setTool(Device::Mouse, ToolId::Note, {{QStringLiteral("fill"), 0xffbfe0ffu}});
        b.click({10, 20});
        const auto first = b.only();
        QCOMPARE(first->as<NoteData>()->size, QSizeF(200, 200));
        QCOMPARE(first->as<NoteData>()->fill, 0xffbfe0ffu);
        QCOMPARE(first->origin, QPointF(10, 20));
        QMimeData m;
        m.setText(QStringLiteral("many words ").repeated(200));
        b.editing->paste(&m);
        const double grown = localBounds(*b.only()).height();
        QVERIFY(grown > 220);
        QVERIFY(std::abs(worldBounds(*b.only()).top() + 80) < 0.01);
        QMetaObject::invokeMethod(b.edit, "selectAll");
        b.type(QStringLiteral("x"));
        QCOMPARE(localBounds(*b.only()).height(), 200.0);
        QCOMPARE(b.only()->origin, first->origin);
        b.click({300, 200});                               // ends, places nothing
        QCOMPARE(b.d().count(), 1);
        b.click({250, 150});
        QCOMPARE(b.d().count(), 2);
        b.press(Qt::Key_Escape);
        QCOMPARE(b.d().count(), 2);                        // an empty note stays
    }
    void changesFromElsewhere() {
        EditorBoard b;
        const auto o = wbtest::note({0, 0}, QStringLiteral("abc"));
        b.d().apply({{}, {{nullptr, o}}, {}, {}});
        b.editing->begin(o->id);
        b.type(QStringLiteral("d"));
        b.services.edit->setNoteFill(0xffc8efc0);          // must keep the new letter
        QVERIFY(b.editing->active());
        b.type(QStringLiteral("e"));
        b.services.edit->recolor(0xff0000ff);
        b.editing->commit();
        QCOMPARE(b.text(b.only()), QStringLiteral("abcde"));
        QCOMPARE(b.only()->as<NoteData>()->fill, 0xffc8efc0u);
        b.editing->begin(o->id);
        b.d().apply({{}, {{b.only(), nullptr}}, {}, {}});
        QVERIFY(!b.editing->active());
    }
    void toolChangeAndClosing() {
        EditorBoard b;
        b.services.router->setTool(Device::Mouse, ToolId::Text);
        b.click({0, 0});
        b.type(QStringLiteral("one"));
        b.services.router->setTool(Device::Mouse, ToolId::Draw);
        QVERIFY(!b.editing->active());
        QCOMPARE(b.text(b.only()), QStringLiteral("one"));
        b.editing->begin(b.only()->id);
        b.type(QStringLiteral(" two"));
        b.editing->setContext(nullptr);
        QCOMPARE(b.text(b.only()), QStringLiteral("one two"));
        b.editing->setContext(b.context.get());
    }
    void pressOnToolbarKeepsEditing() {
        EditorBoard b;
        b.panel()->setVisible(true);
        b.services.router->setTool(Device::Mouse, ToolId::Text);
        b.click({0, 0});
        b.type(QStringLiteral("one"));
        const QPointF p(b.view.width() - 20, 20);
        b.mouseWindow(QEvent::MouseButtonPress, p); b.mouseWindow(QEvent::MouseButtonRelease, p);
        QVERIFY(b.editing->active());
        b.click(worldBounds(*b.only()).center());           // inside the text
        QVERIFY(b.editing->active());
        wbtest::TabletSim pen(&b.view);
        pen.press(b.at({-200, 100})); pen.release(b.at({-200, 100}));
        QVERIFY(!b.editing->active());
    }
    void shortcuts() {
        EditorBoard b;
        const auto o = wbtest::textBox({0, 0}, QStringLiteral("abc"));
        b.d().apply({{}, {{nullptr, o}}, {}, {}});
        b.editing->begin(o->id);
        struct K { int key; Qt::KeyboardModifiers m; QString text; bool mine; };
        for (const K& k : {K{Qt::Key_Left, {}, {}, true}, K{Qt::Key_Space, {}, QStringLiteral(" "), true}, K{Qt::Key_Left, Qt::ShiftModifier, {}, true},
                           K{Qt::Key_Delete, {}, {}, true}, K{Qt::Key_Escape, {}, {}, true}, K{Qt::Key_D, Qt::ControlModifier, {}, true},
                           K{Qt::Key_0, Qt::ControlModifier, {}, false}, K{Qt::Key_S, Qt::AltModifier, QStringLiteral("s"), false},
                           K{Qt::Key_E, Qt::ControlModifier, {}, false}, K{Qt::Key_Q, Qt::ControlModifier | Qt::AltModifier, QStringLiteral("@"), true}}) {
            QKeyEvent e(QEvent::ShortcutOverride, k.key, k.m, k.text);
            e.ignore();
            QCoreApplication::sendEvent(&b.view, &e);
            QVERIFY2(e.isAccepted() == k.mine, qPrintable(QString::number(k.key)));
        }
        b.press(Qt::Key_Return, Qt::ShiftModifier, QStringLiteral("\r"));
        b.type(QStringLiteral("d"));
        b.editing->commit();
        QCOMPARE(b.text(b.only()), QStringLiteral("abc\nd"));
    }
    void pasteKeepsOnlyFormats() {
        EditorBoard b;
        b.services.router->setTool(Device::Mouse, ToolId::Text);
        b.click({0, 0});
        b.type(QStringLiteral("ac"));
        b.edit->setProperty("cursorPosition", 1);
        QMimeData m;
        m.setHtml(QStringLiteral("<p><b>B</b><img src='x.png'><a href='http://a.b'>L</a></p><table><tr><td>T</td></tr></table>"));
        b.editing->paste(&m);
        for (const auto& f : b.textDocument()->allFormats()) QVERIFY(!f.isImageFormat() && !f.isTableFormat() && !f.isListFormat());
        b.type(QStringLiteral("x"));
        b.editing->commit();
        QCOMPARE(b.text(b.only()), QStringLiteral("aBL\nTxc"));
        QVERIFY(runsOf(*b.only())->at(1).bold);
    }
    void otherTextFields() {
        EditorBoard b;
        QQmlComponent c(b.view.engine());
        c.setData("import QtQuick\nTextInput { width: 50; height: 20 }", {});
        auto* field = qobject_cast<QQuickItem*>(c.create());
        field->setParent(b.view.rootObject());
        field->setParentItem(b.view.rootObject());
        field->forceActiveFocus();                         // renaming the board
        b.services.router->setTool(Device::Mouse, ToolId::Text);
        b.click({0, 0});
        b.type(QStringLiteral("abc"));
        QCOMPARE(b.text(b.only()), QStringLiteral("abc"));
        field->forceActiveFocus();                         // a size typed into the toolbar
        b.select(0, 3);
        b.editing->applyFormat({{QStringLiteral("size"), 33}});
        QVERIFY(field->hasActiveFocus() && b.editing->active());
        QCOMPARE(runsOf(*b.only())->first().size, 33.f);
    }
    void longText() {
        EditorBoard b;
        const auto o = wbtest::textBox({0, 0}, QStringLiteral("Some words of a long text. ").repeated(400));
        b.d().apply({{}, {{nullptr, o}}, {}, {}});
        b.editing->begin(o->id);
        QElapsedTimer t;
        t.start();
        for (int i = 0; i < 20; ++i) b.type(QStringLiteral("x"));
        qInfo("one letter in a text with 10,800 characters: %.1f ms", t.nsecsElapsed() / 2e7);
    }
    void overlayLoadedLate() {
        EditorBoard b;
        delete b.overlay;
        const auto o = wbtest::textBox({0, 0}, QStringLiteral("abc"));
        b.d().apply({{}, {{nullptr, o}}, {}, {}});
        b.editing->begin(o->id);
        QVERIFY(b.editing->active());
        b.addOverlay();
        QVERIFY(b.edit->hasActiveFocus());
        b.type(QStringLiteral("d"));
        b.editing->commit();
        QCOMPARE(b.text(b.only()), QStringLiteral("abcd"));
        delete b.overlay;                                  // still no crash without one
        b.editing->begin(o->id);
        b.editing->applyFormat({{QStringLiteral("bold"), true}});
        b.editing->commit();
        QCOMPARE(b.text(b.only()), QStringLiteral("abcd"));
    }
};
WB_TEST_MAIN(T)
#include "test_editing.moc"
