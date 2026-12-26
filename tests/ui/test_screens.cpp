// Pictures of every screen and popup for tests/ui/screens, and a check that nothing leaves the window
// or covers another panel.
#include "UiTest.h"
#include <QDir>
using namespace wbtest;

class T : public QObject {
    Q_OBJECT
    const int m_scale = qRound(QGuiApplication::primaryScreen()->devicePixelRatio() * 100);
    void shot(UiTest& t, const QString& name, bool check = true) {
        QTest::mouseMove(t.window, QPoint(t.window->width() / 2, 4));     // no hover effects
        t.settle(350);
        if (check) {
            const QString p = t.layoutProblems();
            QVERIFY2(p.isEmpty(), qPrintable(name + ": " + p));
        }
        const QImage i = t.grab();
        QVERIFY(!i.isNull());
        QVERIFY(i.save(QStringLiteral(SCREENS "/%1-%2.png").arg(qEnvironmentVariableIsSet("WB_DARK") ? "night-" + name : name).arg(m_scale)));
    }
    static BoardSnapshot content(const Services& s) {
        BoardSnapshot b = emptyBoard("Weekly planning");
        b.pens = s.settings->penPresets().first().pens;
        b.style.pattern = Pattern::Dots;
        b.objects = {stroke({-300, -100}, {-120, -60}, Texture::Pen, 4, 0xff1f5fd0), stroke({-300, 0}, {-120, 30}, Texture::Pencil, 6, 0xff6b6b6b),
                     stroke({-300, 90}, {-120, 90}, Texture::Highlighter, 20, 0xffffe600), shape(ShapeKind::Ellipse, {60, -40}, {160, 100}, 4, 0xffd13438),
                     note({280, 40}, "Remember the milk"), textBox({60, 90}, "Some text")};
        return b;
    }
private slots:
    void homeScreens() {
        UiTest t;
        shot(t, "home-empty");
        QTest::qWait(1);
        const char* names[]{"Weekly planning", "Biology, chapter 4", "A very long title that does not fit into the card at all", "Ideas", "Kitchen", "Trip to Alexandria", "Maths"};
        qint64 when = QDateTime::currentMSecsSinceEpoch();
        for (const char* n : names) {
            BoardSnapshot b = content(t.services);
            b.title = n;
            for (auto& o : b.objects) { Object c = *o; c.id = newId(); o = makeObject(c); }
            const auto id = t.library->add(b, {});
            t.library->dates.insert(*id.value, when);
            when -= 26 * 3600'000;
        }
        t.settle();
        QVERIFY(t.openFirst());                              // for a thumbnail
        t.doc().apply({"x", {{nullptr, stroke({-100, 200}, {200, 200})}}, {}, {}});
        QVERIFY(t.click("back"));
        QTRY_VERIFY(t.find("home"));
        shot(t, "home");
        QVERIFY(t.click("cardMenu"));
        shot(t, "home-card-menu");
        t.key(Qt::Key_Escape);
        t.settle();
        t.find("boards")->setProperty("currentIndex", 1);
        t.find("boards")->forceActiveFocus();
        t.key(Qt::Key_F2);
        shot(t, "home-rename");
        t.key(Qt::Key_Escape);
        QVERIFY(t.click("choosePreset"));
        shot(t, "home-presets");
        t.key(Qt::Key_Escape);
        t.settle();
        QVERIFY(t.click("cardMenu"));
        QVERIFY(t.click("menuDelete"));
        shot(t, "home-delete-question");
        QVERIFY(t.click("deleteConfirm"));
        shot(t, "home-deleted-message");
        QVERIFY(t.click("search"));
        t.type("xyz");
        shot(t, "home-nothing-found");
        t.key(Qt::Key_Escape);
        t.library->problem = OpenProblem::Damaged;
        t.library->problemText = "The file of this board cannot be read completely.";
        t.library->backup = QDateTime::currentMSecsSinceEpoch() - 90'000'000;
        t.settle();
        QVERIFY(t.click("card"));
        QTRY_VERIFY(t.opened("problemDialog"));
        shot(t, "home-damaged");
        t.window->resize(720, 480);
        t.key(Qt::Key_Escape);
        shot(t, "home-small");
        NO_WARNINGS;
    }
    void boardScreens() {
        UiTest t;
        QVERIFY(t.openBoard(content(t.services)));
        t.canvas()->setView({{0, 0}, 1}, false);
        shot(t, "board");
        const auto open = [&](const char* button, const char* popup, const char* name) {
            QVERIFY(t.click(button));
            if (!t.opened(popup)) QVERIFY(t.click(button));
            QVERIFY(t.opened(popup));
            shot(t, name);
            t.key(Qt::Key_Escape);
            t.settle();
        };
        t.services.settings->setRecentColors({0xff123456, 0xffabcdef, 0xff00aa88});
        open("pen-0", "penPopup", "board-pen");
        open("pen-1", "penPopup", "board-pencil");
        open("pen-2", "penPopup", "board-highlighter");
        open("tool-erase", "eraserPopup", "board-eraser");
        open("tool-shapes", "shapesPopup", "board-shapes");
        open("tool-note", "notePopup", "board-note");
        open("tool-insert", "insertPopup", "board-insert");
        open("background", "backgroundPopup", "board-background");
        open("boardPresets", "boardPresetPopup", "board-presets");
        open("export", "exportDialog", "board-export");
        QVERIFY(t.click("tool-select"));
        t.selection().set({t.doc().inOrder()[3]->id});
        shot(t, "board-selection");
        open("selColor", "selColorPopup", "board-selection-color");
        for (const auto& o : t.doc().inOrder()) if (o->as<ShapeData>()) { t.selection().set({o->id}); break; }
        open("selLineStyle", "selLineStylePopup", "board-line-style");
        t.selection().set({t.doc().inOrder()[4]->id, t.doc().inOrder()[3]->id});
        shot(t, "board-selection-text");
        open("selFont", "fontPopup", "board-font");
        open("selSize", "sizePopup", "board-size");
        open("selFill", "selFillPopup", "board-note-fill");
        t.selection().clear();
        t.router->setSeen();
        t.router->device = Device::Pen;
        QVERIFY(t.click("pen-0"));
        shot(t, "board-tablet-marks");
        QVERIFY(t.click("title"));
        shot(t, "board-title");
        t.key(Qt::Key_Escape);
        t.session()->set(SaveState::Failing);
        shot(t, "board-save-failing");
        QVERIFY(t.click("back"));
        shot(t, "board-not-saved");
        QVERIFY(t.click("problemClose"));
        t.session()->set(SaveState::Saved);
        NO_WARNINGS;
    }
    void darkBoard() {
        UiTest t;
        BoardSnapshot b = content(t.services);
        b.style = {0xff14213d, Pattern::Grid, 32};
        QVERIFY(t.openBoard(b));
        t.canvas()->setView({{0, 0}, 1}, false);
        shot(t, "dark-board");
        t.selection().set({b.objects[3]->id});
        shot(t, "dark-selection");
        t.selection().clear();
        QVERIFY(t.click("pen-0"));
        QVERIFY(t.click("pen-0"));
        t.session()->setPens({{t.session()->pens()[0].id, "White", Texture::Pen, 4, 0xffffffff}, t.session()->pens()[1]});
        shot(t, "dark-white-pen");
        t.key(Qt::Key_Escape);
        t.settle();
        QVERIFY(t.click("background"));
        shot(t, "dark-background");
        NO_WARNINGS;
    }
    void smallBoard() {
        UiTest t({720, 480});
        BoardSnapshot b = content(t.services);
        b.title = "A very long title that does not fit beside the buttons";
        while (b.pens.size() < 10) { b.pens << b.pens[0]; b.pens.last().id = newId(); }
        QVERIFY(t.openBoard(b));
        shot(t, "small-board");
        QVERIFY(t.click("more"));
        shot(t, "small-more");
        t.key(Qt::Key_Escape);
        QVERIFY(t.click("pen-0"));
        QVERIFY(t.click("pen-0"));
        shot(t, "small-pen");
        t.key(Qt::Key_Escape);
        t.settle();
        QVERIFY(t.click("background"));
        shot(t, "small-background");
        t.key(Qt::Key_Escape);
        t.settle();
        QVERIFY(t.click("tool-select"));
        t.selection().set({b.objects[4]->id, b.objects[3]->id});
        shot(t, "small-selection");
        QVERIFY(t.click("export"));
        shot(t, "small-export");
        t.key(Qt::Key_Escape);
        t.session()->set(SaveState::Failing);
        shot(t, "small-save-failing");
        t.session()->set(SaveState::Saved);
        NO_WARNINGS;
    }
    void contentScreens() {                    // see phases/status/P07.md for the build with the real content module
        if (!QFile::exists(":/wb/content/EmojiPicker.qml")) QSKIP("built without the real module content");
        QTemporaryDir dir;
        const QString path = dir.filePath("two.pdf");
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(samplePdf(2));
        f.close();
        for (const bool small : {false, true}) {
            UiTest t(small ? QSize(800, 560) : QSize(1200, 760));
            QVERIFY(t.openBoard(emptyBoard()));
            QVERIFY(t.click("tool-emoji"));
            QTRY_VERIFY(t.opened("emojiPopup"));
            shot(t, small ? "small-emoji" : "board-emoji");
            t.key(Qt::Key_Escape);
            t.settle();
            t.services.import->addFiles({path}, {0, 0});
            QTRY_VERIFY(t.popup("pdfImport") && t.opened("pdfImport"));
            shot(t, small ? "small-pdf" : "board-pdf");
            t.key(Qt::Key_Escape);
            t.settle();
        }
    }
    void settingsScreens() {
        UiTest t;
        QVERIFY(t.click("settings"));
        const char* names[]{"general", "presets", "devices", "export", "about"};
        for (int i = 0; i < 5; ++i) {
            QVERIFY(t.click(QStringLiteral("page-%1").arg(i)));
            shot(t, QStringLiteral("settings-") + names[i]);
        }
        QVERIFY(t.click("page-1"));
        QVERIFY(t.click("presetPen-0"));
        shot(t, "settings-preset-pen");
        t.key(Qt::Key_Escape);
        t.settle();
        QVERIFY(t.click("page-2"));
        QVERIFY(t.click("penButton1"));
        shot(t, "settings-choice");
        t.key(Qt::Key_Escape);
        t.window->resize(720, 480);
        for (int i = 0; i < 5; ++i) {
            QVERIFY(t.click(QStringLiteral("page-%1").arg(i)));
            shot(t, QStringLiteral("small-settings-") + names[i]);
        }
        QVERIFY(t.click("page-0"));
        t.popup("folderDialog")->setProperty("folder", QUrl::fromLocalFile("C:/Users/Someone/OneDrive - A Long Company Name/Documents/School and work/All my whiteboards"));
        QMetaObject::invokeMethod(t.popup("folderDialog"), "open");
        shot(t, "small-settings-folder");
        NO_WARNINGS;
    }
};
WB_TEST_MAIN(T)
#include "test_screens.moc"
