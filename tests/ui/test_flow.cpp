// The way a user goes: create, rename, draw, change pen, close, reopen, delete, undo.
#include "UiTest.h"
#include <QElapsedTimer>
#include <QSignalSpy>
using namespace wbtest;

class T : public QObject {
    Q_OBJECT
private slots:
    void session() {
        UiTest t;
        QVERIFY(t.find("empty"));
        QVERIFY(t.click("firstBoard"));
        QTRY_VERIFY(t.session());
        t.settle();
        QVERIFY(!t.find("home"));
        QCOMPARE(t.session()->title(), QStringLiteral("Untitled board"));

        // rename
        QVERIFY(t.click("title"));
        QVERIFY(t.find("titleField"));
        t.key(Qt::Key_A, Qt::ControlModifier);
        t.type("My plan");
        t.key(Qt::Key_Return);
        QCOMPARE(t.session()->title(), QStringLiteral("My plan"));
        QVERIFY(t.window->title().startsWith("My plan"));

        // draw with the first pen, then the second one
        QVERIFY(!t.find("undo")->isEnabled());
        QVERIFY(t.click("pen-0"));
        QVERIFY(!t.opened("penPopup"));
        t.drag({300, 300}, {500, 350});
        QCOMPARE(t.doc().count(), 1);
        QVERIFY(t.find("undo")->isEnabled());
        QVERIFY(t.click("pen-1"));
        t.drag({300, 400}, {500, 450});
        QCOMPARE(t.doc().count(), 2);
        QCOMPARE(int(t.doc().inOrder().last()->as<StrokeData>()->texture), int(Texture::Pencil));

        // change the pen: the second press opens its popup
        QVERIFY(t.click("pen-1"));
        QVERIFY(t.opened("penPopup"));
        QVERIFY(t.click("penTexture1"));
        QCOMPARE(int(t.session()->pens()[1].texture), int(Texture::Ink));
        QCOMPARE(int(t.router->context->pen.texture), int(Texture::Ink));
        // A stroke right beside the popup closes it and is drawn at once.
        t.drag({120, 300}, {120, 420});
        QCOMPARE(t.doc().count(), 3);
        t.settle();
        QVERIFY(!t.opened("penPopup"));
        QCOMPARE(int(t.doc().inOrder().last()->as<StrokeData>()->texture), int(Texture::Ink));
        QVERIFY(t.click("undo"));
        QCOMPARE(t.doc().count(), 2);
        QVERIFY(t.click("redo"));
        QCOMPARE(t.doc().count(), 3);

        // close and open again
        const QUuid id = t.session()->boardId();
        QVERIFY(t.click("back"));
        QTRY_VERIFY(t.find("home"));
        QVERIFY(!t.session());
        t.settle();
        QCOMPARE(t.library->boards().size(), 1);
        QVERIFY(!t.library->boards().first().thumbnail.isEmpty());
        QVERIFY(t.find("card")->property("thumbnail").toString().startsWith("image://"));
        QVERIFY(t.openFirst());
        QCOMPARE(t.session()->boardId(), id);
        QCOMPARE(t.doc().count(), 3);
        QCOMPARE(int(t.session()->pens()[1].texture), int(Texture::Ink));
        QCOMPARE(t.router->context->pen.id, t.session()->pens()[1].id);   // the pen used last here
        QVERIFY(t.click("back"));
        QTRY_VERIFY(t.find("home"));
        t.settle();

        // the stand-in for storage has no files, so there is nothing to reveal
        QVERIFY(t.click("cardMenu"));
        if (!QFile::exists(t.library->boards().first().path)) {
            QVERIFY(t.click("menuReveal"));
            QVERIFY(t.find("message"));
            QCOMPARE(t.find("message")->property("text").toString(), QStringLiteral("The file of this board was not found."));
        } else {
            QVERIFY(t.find("menuReveal"));                // would open a window of Explorer
            t.key(Qt::Key_Escape);
            t.settle();
        }

        // delete, which asks first, and undo
        QVERIFY(t.click("cardMenu"));
        QVERIFY(t.click("menuDelete"));
        QVERIFY(t.opened("deleteDialog"));
        QCOMPARE(t.library->boards().size(), 1);
        QVERIFY(t.click("deleteCancel"));
        QVERIFY(!t.opened("deleteDialog"));
        QCOMPARE(t.library->boards().size(), 1);
        QVERIFY(t.click("cardMenu"));
        QVERIFY(t.click("menuDelete"));
        QVERIFY(t.click("deleteConfirm"));
        QVERIFY(t.library->boards().isEmpty());
        t.settle();
        QVERIFY(t.find("empty"));
        QVERIFY(t.click("messageAction"));
        QCOMPARE(t.library->boards().size(), 1);
        t.settle();
        QVERIFY(t.find("card"));
        QVERIFY(!t.find("messageAction"));
        NO_WARNINGS;
    }
    void homeKeysAndSearch() {
        UiTest t;
        for (const char* n : {"Alpha", "beta", "Gamma 10", "Gamma 9"}) { t.library->add(emptyBoard(n), {}); QTest::qWait(3); }
        t.settle();
        auto* grid = t.find("boards");
        const auto titles = [&] {
            QStringList out;
            UiTest::walk(grid, [&](QQuickItem* i) { if (i->objectName() == "card") out << i->property("title").toString(); });
            return out;
        };
        QCOMPARE(grid->property("count").toInt(), 4);
        QVERIFY(t.click("sort"));
        QObject* model = grid->property("model").value<QObject*>();
        QVERIFY(model->property("byName").toBool());
        auto* m = qobject_cast<QAbstractItemModel*>(model);
        QStringList order;
        for (int i = 0; i < 4; ++i) order << m->index(i, 0).data().toString();
        QCOMPARE(order, QStringList({"Alpha", "beta", "Gamma 9", "Gamma 10"}));
        QVERIFY(t.click("search"));
        t.type("gam");
        t.settle();
        QCOMPARE(titles().size(), 2);
        t.key(Qt::Key_Escape);
        t.settle();
        QCOMPARE(titles().size(), 4);
        // rename with F2; typing letters must not do anything else
        grid->setProperty("currentIndex", 0);
        t.key(Qt::Key_F2);
        QVERIFY(t.find("renameField"));
        t.type("Zed");
        t.key(Qt::Key_Return);
        t.settle();
        QVERIFY(!t.session());                            // that Return was only for the name
        QVERIFY(titles().contains("Zed"));
        QVERIFY(!titles().contains("Alpha"));
        // Esc keeps the old name
        t.key(Qt::Key_F2);
        t.type("Wrong");
        t.key(Qt::Key_Escape);
        t.settle();
        QVERIFY(!titles().contains("Wrong"));
        grid->setProperty("currentIndex", 0);
        t.key(Qt::Key_Delete);
        QVERIFY(t.opened("deleteDialog"));
        t.key(Qt::Key_Escape);
        t.settle();
        QVERIFY(!t.opened("deleteDialog"));
        QCOMPARE(titles().size(), 4);
        t.key(Qt::Key_Delete);                            // the list has the focus again
        QVERIFY(t.opened("deleteDialog"));
        t.key(Qt::Key_Return);
        t.settle();
        QVERIFY(!t.session());                            // that Return was only for the question
        QCOMPARE(titles().size(), 3);
        t.key(Qt::Key_Return);
        QTRY_VERIFY(t.session());
        t.settle();
        NO_WARNINGS;
    }
    void penLimits() {
        UiTest t;
        QVERIFY(t.openBoard(emptyBoard()));
        for (int n = 4; n <= 10; ++n) {
            QVERIFY(t.click("addPen"));
            QCOMPARE(t.session()->pens().size(), n);
            QVERIFY(t.opened("penPopup"));
        }
        QVERIFY(!t.find("addPen")->isEnabled());
        QVERIFY(!t.find("penDuplicate")->isEnabled());
        QObject* pens = t.popup("penPopup")->property("contentItem").value<QObject*>()->property("pens").value<QObject*>();
        int index = 0;
        QVERIFY(QMetaObject::invokeMethod(pens, "add", Q_RETURN_ARG(int, index)));
        QCOMPARE(index, -1);
        QCOMPARE(t.session()->pens().size(), 10);
        for (int n = 9; n >= 1; --n) {
            if (!t.opened("penPopup")) { QVERIFY(t.click("pen-0")); if (!t.opened("penPopup")) QVERIFY(t.click("pen-0")); }
            QVERIFY(t.click("penDelete"));
            QCOMPARE(t.session()->pens().size(), n);
            QVERIFY(!t.opened("penPopup"));
        }
        QVERIFY(t.click("pen-0"));
        if (!t.opened("penPopup")) QVERIFY(t.click("pen-0"));
        QVERIFY(!t.find("penDelete")->isEnabled());
        bool removed = true;
        pens = t.popup("penPopup")->property("contentItem").value<QObject*>()->property("pens").value<QObject*>();
        QVERIFY(QMetaObject::invokeMethod(pens, "remove", Q_RETURN_ARG(bool, removed), Q_ARG(int, 0)));
        QVERIFY(!removed);
        QCOMPARE(t.session()->pens().size(), 1);
        NO_WARNINGS;
    }
    void toolsAndPopups() {
        UiTest t;
        BoardSnapshot s = emptyBoard();
        s.objects = {shape(ShapeKind::Polygon, {0, 0}, {200, 120}, 4, 0xff000000), note({300, 0}, "Hello")};
        QVERIFY(t.openBoard(s));
        const auto tool = [&] { return t.router->tool(Device::Mouse); };
        QCOMPARE(tool(), ToolId::Select);
        QVERIFY(t.click("tool-erase"));
        QCOMPARE(tool(), ToolId::Erase);
        QVERIFY(!t.opened("eraserPopup"));
        QVERIFY(t.click("tool-erase"));
        QVERIFY(t.opened("eraserPopup"));
        QObject* prefs = t.find("eraserSize");
        QVERIFY(prefs);
        QVERIFY(t.click("tool-erase"));                 // the button toggles
        QVERIFY(!t.opened("eraserPopup"));
        QVERIFY(t.click("tool-shapes"));
        QVERIFY(t.click("shape-doubleArrow"));
        QCOMPARE(tool(), ToolId::Arrow);
        QVERIFY(t.router->toolOptions(Device::Mouse).value("double").toBool());
        QVERIFY(t.click("tool-shapes"));
        QVERIFY(t.click("shape-ellipse"));
        QCOMPARE(tool(), ToolId::Shape);
        QCOMPARE(t.router->toolOptions(Device::Mouse).value("shape").toString(), QStringLiteral("ellipse"));
        QCOMPARE(t.router->toolOptions(Device::Mouse).value("style").toInt(), 0);
        QVERIFY(t.click("tool-shapes"));
        QVERIFY(QMetaObject::invokeMethod(t.find("shapeLineStyle"), "chosen", Q_ARG(QVariant, 1)));
        QCOMPARE(t.router->toolOptions(Device::Mouse).value("style").toInt(), 1);
        QCOMPARE(t.router->toolOptions(Device::Mouse).value("shape").toString(), QStringLiteral("ellipse"));
        QVERIFY(t.click("shape-arrow"));
        QCOMPARE(t.router->toolOptions(Device::Mouse).value("style").toInt(), 1);
        QVERIFY(t.click("tool-text"));
        QCOMPARE(tool(), ToolId::Text);
        QVERIFY(t.click("tool-note"));
        QCOMPARE(tool(), ToolId::Note);
        QVERIFY(t.router->toolOptions(Device::Mouse).contains("fill"));
        t.key(Qt::Key_Escape);
        t.settle();
        QVERIFY(!t.opened("notePopup"));

        // The pen's button presses set the pen's tool, the mouse keeps its own.
        t.router->setSeen();
        t.router->device = Device::Pen;
        QVERIFY(t.click("tool-select"));
        QCOMPARE(t.router->tool(Device::Pen), ToolId::Select);
        QCOMPARE(tool(), ToolId::Note);
        t.router->device = Device::Mouse;
        QVERIFY(t.click("tool-select"));

        // While a menu of the selection bar closes, it stays where it was, whether the press ends the selection or
        // makes another one.
        for (const QPointF board : {QPointF(-420, 250), QPointF(0, 0)}) {
            t.canvas()->setView({{0, 0}, 1}, false);
            t.selection().set({s.objects[0]->id});
            t.settle();
            QVERIFY(t.click("selColor"));
            QVERIFY(t.opened("selColorPopup"));
            QObject* popup = t.popup("selColorPopup");
            const auto place = [&] {
                auto* i = popup->property("background").value<QQuickItem*>();
                return i->mapToScene({0, 0});
            };
            const QPointF was = place(), item = t.canvas()->toScreen(board);
            const QPoint at = t.canvas()->item()->mapToScene(board.isNull() ? t.canvas()->toScreen(t.doc().object(s.objects[1]->id)->origin) : item).toPoint();
            QTest::mousePress(t.window, Qt::LeftButton, {}, at);
            int seen = 0;
            const auto look = [&] {
                QElapsedTimer timer;
                timer.start();
                while (timer.elapsed() < 250 && popup->property("visible").toBool()) {
                    ++seen;
                    const QPointF is = place();
                    QVERIFY2(std::hypot(is.x() - was.x(), is.y() - was.y()) < 1.5, qPrintable(QStringLiteral("%1, %2 instead of %3, %4").arg(is.x()).arg(is.y()).arg(was.x()).arg(was.y())));
                    QTest::qWait(5);
                }
            };
            look();
            QTest::mouseRelease(t.window, Qt::LeftButton, {}, at);
            look();
            QVERIFY(seen > 0);
            QTRY_VERIFY(!popup->property("visible").toBool());
            t.selection().clear();
            t.settle();
        }

        // selection bar
        QVERIFY(!t.find("selectionBar"));
        t.selection().set({s.objects[0]->id});
        t.settle();
        QVERIFY(t.find("selectionBar"));
        QVERIFY(!t.find("selFont"));
        QVERIFY(t.click("selColor"));
        QVERIFY(t.opened("selColorPopup"));
        QVERIFY(t.click("hexField"));
        t.key(Qt::Key_A, Qt::ControlModifier);
        t.type("ff8800");
        t.key(Qt::Key_Return);
        QCOMPARE(t.doc().object(s.objects[0]->id)->as<ShapeData>()->color, 0xffff8800u);
        t.key(Qt::Key_Escape);
        t.settle();
        QVERIFY(!t.opened("selColorPopup"));
        QCOMPARE(t.services.settings->recentColors().value(0), 0xffff8800u);
        QVERIFY(t.click("selDuplicate"));
        QCOMPARE(t.doc().count(), 3);
        QVERIFY(t.click("selDelete"));
        QCOMPARE(t.doc().count(), 2);
        QVERIFY(!t.find("selectionBar"));
        t.selection().set({s.objects[1]->id});
        t.settle();
        QVERIFY(t.find("selFont"));
        QVERIFY(t.click("sel-bold"));
        QCOMPARE(t.text->applied.last().value("bold").toBool(), true);
        // different formats: empty instead of a wrong value
        t.text->format = {{}, "Georgia", 24, false, false, false, 0xff1f5fd0};
        emit t.text->changed();
        QCOMPARE(t.find("selFontText")->property("text").toString(), QStringLiteral("Georgia"));
        QCOMPARE(t.find("selSizeText")->property("text").toString(), QStringLiteral("24"));
        QVERIFY(!t.find("mixedColor"));
        t.text->format = {{}, {}, 0, false, false, false, 0};
        emit t.text->changed();
        QCOMPARE(t.find("selFontText")->property("text").toString(), QString());
        QCOMPARE(t.find("selSizeText")->property("text").toString(), QString());
        QVERIFY(t.find("mixedColor"));
        QVERIFY(t.click("selSize"));
        QVERIFY(t.opened("sizePopup"));
        QVERIFY(t.click("selFont"));
        QVERIFY(!t.opened("sizePopup"));
        QVERIFY(t.opened("fontPopup"));
        t.key(Qt::Key_Escape);
        t.settle();

        // background: one undo step per change
        QVERIFY(t.click("background"));
        QObject* pattern = t.find("pattern");
        QVERIFY(QMetaObject::invokeMethod(pattern, "chosen", Q_ARG(QVariant, 2)));
        QCOMPARE(int(t.doc().style().pattern), 2);
        t.doc().undo();
        QCOMPARE(int(t.doc().style().pattern), 0);
        NO_WARNINGS;
    }
    void patternOpacity() {
        UiTest t;
        QVERIFY(t.openBoard(emptyBoard()));
        QVERIFY(t.click("background"));
        QVERIFY(!t.find("patternOpacity")->isEnabled());           // there is no pattern yet
        t.doc().apply({{}, {}, std::pair(t.doc().style(), BoardStyle{0xffffffff, Pattern::Grid, 32}), {}});
        t.settle();
        auto* slider = t.find("patternOpacity");
        QVERIFY(slider->isEnabled());
        QCOMPARE(qRound(slider->property("value").toDouble()), 16);
        const QRectF s = t.rect(slider);
        const auto x = [&](double percent) { return s.left() + 13 + (s.width() - 26) * (percent - 2) / 98; };
        const auto darkest = [&] {                                 // of the empty canvas
            const QImage i = t.grab().copy(300, 300, 80, 80);
            int least = 255;
            for (int b = 0; b < i.height(); ++b) for (int a = 0; a < i.width(); ++a) least = std::min(least, i.pixelColor(a, b).red());
            return least;
        };
        QVERIFY2(std::abs(darkest() - 215) < 6, qPrintable(QString::number(darkest())));
        t.drag({x(16), s.center().y()}, {x(80), s.center().y()});
        QVERIFY2(std::abs(darkest() - 255 * (1 - t.doc().style().opacity)) < 6, qPrintable(QString::number(darkest())));
        QVERIFY2(std::abs(t.doc().style().opacity - 0.8f) < 0.03f, qPrintable(QString::number(t.doc().style().opacity)));
        t.doc().undo();                                            // the drag is one step
        QCOMPARE(t.doc().style().opacity, 0.f);
        QCOMPARE(qRound(slider->property("value").toDouble()), 16);
        NO_WARNINGS;
    }
    // Hints and popups live in Qt's overlay; none of them may keep a press from the canvas.
    void pressBesideAHint() {
        UiTest t;
        QVERIFY(t.openBoard(emptyBoard()));
        QVERIFY(t.click("pen-0"));
        QTest::mouseMove(t.window, t.rect(t.find("tool-text")).center().toPoint());
        t.settle(900);                                             // the hint is visible now
        t.drag({300, 300}, {500, 300});
        QCOMPARE(t.doc().count(), 1);
        for (const char* n : {"tool-shapes", "tool-note", "tool-insert"}) {   // opened and closed again
            QVERIFY(t.click(n));
            t.key(Qt::Key_Escape);
            t.settle();
        }
        QVERIFY(t.click("pen-0"));
        t.drag({300, 400}, {500, 400});
        QCOMPARE(t.doc().count(), 2);
        NO_WARNINGS;
    }
    // Only with the real module "content"; the stand-in has neither picker nor dialog.
    void emojiPickerAndPdfDialog() {
        if (!QFile::exists(":/wb/content/EmojiPicker.qml")) QSKIP("built without the real module content");
        UiTest t;
        QVERIFY(t.openBoard(emptyBoard()));
        QVERIFY(t.click("tool-emoji"));
        QVERIFY(t.opened("emojiPopup"));
        t.type("rocket");                                          // the search has the focus
        t.settle();
        t.key(Qt::Key_Return);
        t.settle();
        QVERIFY(!t.opened("emojiPopup"));
        QCOMPARE(t.router->tool(Device::Mouse), ToolId::Emoji);
        QVERIFY(!t.router->toolOptions(Device::Mouse).value("code").toString().isEmpty());
        t.clickAt({400, 300});
        QCOMPARE(t.doc().count(), 1);
        t.key(Qt::Key_Escape);
        QCOMPARE(t.router->tool(Device::Mouse), ToolId::Select);
        QVERIFY(t.click("tool-emoji"));                            // the second time as well
        QVERIFY(t.opened("emojiPopup"));
        t.key(Qt::Key_Escape);
        t.settle();
        QVERIFY(!t.opened("emojiPopup"));

        QTemporaryDir dir;
        const QString path = dir.filePath("two.pdf");
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(samplePdf(2));
        f.close();
        t.services.import->addFiles({path}, {0, 0});
        QTRY_VERIFY(t.popup("pdfImport") && t.opened("pdfImport"));
        t.key(Qt::Key_A, Qt::ControlModifier);                     // the dialog has the keyboard
        QVERIFY(t.selection().isEmpty());
        QMetaObject::invokeMethod(t.popup("pdfImport"), "add");
        QTRY_COMPARE(t.doc().count(), 3);
        NO_WARNINGS;
    }
    void colorField() {
        UiTest t;
        QVERIFY(t.openBoard(emptyBoard()));
        QVERIFY(t.click("pen-0"));
        QVERIFY(t.click("pen-0"));
        QSignalSpy spy(t.session().get(), &IBoardSession::pensChanged);
        const QRectF f = t.rect(t.find("colorField"));
        t.drag(f.topLeft() + QPointF(20, 80), f.topRight() + QPointF(-1, 1));
        QCOMPARE(spy.count(), 1);                          // one change for the whole drag
        const QColor c(t.session()->pens()[0].color);
        QVERIFY2(c.hsvSaturationF() > 0.95 && c.valueF() > 0.95, qPrintable(c.name()));
        const QRectF s = t.rect(t.find("penThickness"));
        t.drag({s.left() + 14, s.center().y()}, {s.right() - 14, s.center().y()});
        QCOMPARE(spy.count(), 2);
        QVERIFY(t.session()->pens()[0].thickness > 22);
        NO_WARNINGS;
    }
    void colorPickerHexFollowsDrag() {
        UiTest t;
        QVERIFY(t.openBoard(emptyBoard()));
        QVERIFY(t.click("background"));
        QVERIFY(t.opened("backgroundPopup"));
        QQuickItem* hex = t.find("hexField");
        QQuickItem* field = t.find("colorField");
        QQuickItem* hue = t.find("hueSlider");
        QVERIFY(hex && field && hue);

        // Enter a hex color first so hexField holds activeFocus.
        QVERIFY(t.click("hexField"));
        t.key(Qt::Key_A, Qt::ControlModifier);
        t.type("ff8800");
        t.key(Qt::Key_Return);
        t.settle(50);
        QCOMPARE(t.doc().style().background, 0xffff8800u);
        QCOMPARE(hex->property("text").toString(), QStringLiteral("#FF8800"));

        // Dragging inside colorField must release hexField and update its text live while held.
        const QRectF f = t.rect(field);
        const QPoint start = (f.topLeft() + QPointF(10, 10)).toPoint();
        const QPoint mid = (f.bottomLeft() + QPointF(12, -12)).toPoint();
        QTest::mouseMove(t.window, start);
        QTest::mousePress(t.window, Qt::LeftButton, {}, start);
        QTest::mouseMove(t.window, mid, 2);
        t.settle(30);
        QVERIFY(!hex->hasActiveFocus());
        const QString duringFieldDrag = hex->property("text").toString();
        QVERIFY2(duringFieldDrag != QLatin1String("#FF8800"), qPrintable(duringFieldDrag));
        QTest::mouseRelease(t.window, Qt::LeftButton, {}, mid);
        t.settle(50);
        const QColor afterField(t.doc().style().background);
        QCOMPARE(afterField.name().toUpper(), duringFieldDrag);

        // Closing and blurring must not revert to the old hex code.
        t.key(Qt::Key_Escape);
        t.settle();
        QVERIFY(!t.opened("backgroundPopup"));
        QCOMPARE(t.doc().style().background, afterField.rgb());

        // Typing a hex code without Return then dragging hueSlider must update live and not revert.
        QVERIFY(t.click("background"));
        QVERIFY(t.opened("backgroundPopup"));
        hex = t.find("hexField");
        hue = t.find("hueSlider");
        QVERIFY(hex && hue);
        QVERIFY(t.click("hexField"));
        t.key(Qt::Key_A, Qt::ControlModifier);
        t.type("00ff00");
        t.settle(30);
        const QRectF h = t.rect(hue);
        const QPoint hStart = QPoint(qRound(h.left() + h.width() * 0.1), qRound(h.center().y()));
        const QPoint hEnd = QPoint(qRound(h.left() + h.width() * 0.65), qRound(h.center().y()));
        QTest::mouseMove(t.window, hStart);
        QTest::mousePress(t.window, Qt::LeftButton, {}, hStart);
        QTest::mouseMove(t.window, hEnd, 2);
        t.settle(30);
        QVERIFY(!hex->hasActiveFocus());
        const QString duringHueDrag = hex->property("text").toString();
        QVERIFY2(duringHueDrag != QLatin1String("#00FF00"), qPrintable(duringHueDrag));
        QTest::mouseRelease(t.window, Qt::LeftButton, {}, hEnd);
        t.settle(50);
        QCOMPARE(QColor(t.doc().style().background).name().toUpper(), duringHueDrag);
        NO_WARNINGS;
    }
    void smallWindowKeepsEverythingReachable() {
        UiTest t({720, 480});
        BoardSnapshot s = emptyBoard();
        s.pens = t.services.settings->penPresets().first().pens;
        while (s.pens.size() < 10) { s.pens << s.pens[0]; s.pens.last().id = newId(); }
        QVERIFY(t.openBoard(s));
        QVERIFY(t.find("more"));
        QVERIFY(t.click("more"));
        QVERIFY(t.click("tool-text"));                     // the one in the menu
        QCOMPARE(t.router->tool(Device::Mouse), ToolId::Text);
        QVERIFY(t.click("more"));
        QVERIFY(t.click("tool-shapes"));
        QVERIFY(t.opened("shapesPopup"));
        NO_WARNINGS;
    }
};
WB_TEST_MAIN(T)
#include "test_flow.moc"
