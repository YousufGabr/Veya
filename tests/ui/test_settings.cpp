// Settings and presets.
#include "UiTest.h"
#include <QStyleHints>
using namespace wbtest;

class T : public QObject {
    Q_OBJECT
private slots:
    void backgroundPresets() {
        UiTest t;
        ISettings& s = *t.services.settings;
        const QUuid first = s.defaultBackgroundPreset(), pens = s.defaultPenPreset();
        QVERIFY(t.click("settings"));
        QVERIFY(t.click("page-1"));
        QVERIFY(!t.find("backgroundDelete")->isEnabled());             // the default one
        QObject* prefs = t.engine->singletonInstance<QObject*>("Whiteboard.Ui", "Prefs");
        bool ok = true;
        QMetaObject::invokeMethod(prefs->property("backgroundPresets").value<QObject*>(), "remove", Q_RETURN_ARG(bool, ok));
        QVERIFY(!ok);
        // The storage refuses a list without the default preset, so none may ever be sent; only
        // "Make default" changes the default. Nothing here touches the pens.
        int defaultChanges = 0, penChanges = 0;
        connect(&s, &ISettings::changed, this, [&](const QString& k) {
            defaultChanges += k == u"defaultBackgroundPreset";
            penChanges += k == u"penPresets" || k == u"defaultPenPreset";
        });
        QVERIFY(t.click("backgroundAdd"));
        QCOMPARE(s.backgroundPresets().size(), 2);
        QVERIFY(t.click("backgroundName"));
        t.key(Qt::Key_A, Qt::ControlModifier);
        t.type("Maths");
        t.key(Qt::Key_Return);
        QCOMPARE(s.backgroundPresets()[1].name, QStringLiteral("Maths"));
        QVERIFY(QMetaObject::invokeMethod(t.find("pattern"), "chosen", Q_ARG(QVariant, 2)));
        QCOMPARE(int(s.backgroundPresets()[1].style.pattern), 2);
        QCOMPARE(int(s.backgroundPresets()[0].style.pattern), 0);

        QVERIFY(t.click("backgroundDefault"));
        QCOMPARE(s.defaultBackgroundPreset(), s.backgroundPresets()[1].id);
        QVERIFY(!t.find("backgroundDelete")->isEnabled());
        QVERIFY(t.click("backgroundCard-0"));
        QVERIFY(t.find("backgroundDelete")->isEnabled());
        QVERIFY(t.click("backgroundDuplicate"));
        QCOMPARE(s.backgroundPresets().size(), 3);
        QVERIFY(t.click("backgroundDelete"));
        QVERIFY(t.click("backgroundCard-0"));
        QVERIFY(t.click("backgroundDelete"));
        QCOMPARE(s.backgroundPresets().size(), 1);
        QVERIFY(s.defaultBackgroundPreset() != first);
        QCOMPARE(defaultChanges, 1);
        QCOMPARE(penChanges, 0);
        QCOMPARE(s.penPresets().size(), 1);
        QCOMPARE(s.defaultPenPreset(), pens);

        // A new board takes over the background, and the pens of the other list.
        QVERIFY(t.click("settingsBack"));
        QVERIFY(t.click("newBoard"));
        QTRY_VERIFY(t.session());
        QCOMPARE(int(t.doc().style().pattern), 2);
        QCOMPARE(t.session()->pens().size(), 3);
        NO_WARNINGS;
    }
    void penPresets() {
        UiTest t;
        ISettings& s = *t.services.settings;
        const QUuid first = s.defaultPenPreset(), background = s.defaultBackgroundPreset();
        QVERIFY(t.click("settings"));
        QVERIFY(t.click("page-1"));
        QVERIFY(!t.find("penSetDelete")->isEnabled());                 // the default one
        int defaultChanges = 0, backgroundChanges = 0;
        connect(&s, &ISettings::changed, this, [&](const QString& k) {
            defaultChanges += k == u"defaultPenPreset";
            backgroundChanges += k == u"backgroundPresets" || k == u"defaultBackgroundPreset";
        });
        QVERIFY(t.click("penSetAdd"));
        QCOMPARE(s.penPresets().size(), 2);
        QVERIFY(s.penPresets()[1].pens[0].id != s.penPresets()[0].pens[0].id);
        QVERIFY(t.click("penSetName"));
        t.key(Qt::Key_A, Qt::ControlModifier);
        t.type("Sketching");
        t.key(Qt::Key_Return);
        QCOMPARE(s.penPresets()[1].name, QStringLiteral("Sketching"));
        QVERIFY(t.click("presetAddPen"));
        QCOMPARE(s.penPresets()[1].pens.size(), 4);
        QCOMPARE(s.penPresets()[0].pens.size(), 3);
        QVERIFY(t.click("presetPen-3"));
        QVERIFY(t.opened("presetPenPopup"));
        QVERIFY(t.click("penTexture3"));
        QCOMPARE(int(s.penPresets()[1].pens[3].texture), 3);
        QVERIFY(t.click("penDelete"));
        QCOMPARE(s.penPresets()[1].pens.size(), 3);
        for (int i = 0; i < 9; ++i) if (auto* b = t.find("presetAddPen"); b->isEnabled()) QMetaObject::invokeMethod(b, "clicked");
        QCOMPARE(s.penPresets()[1].pens.size(), 10);
        QVERIFY(!t.find("presetAddPen")->isEnabled());

        QVERIFY(t.click("penSetDefault"));
        QCOMPARE(s.defaultPenPreset(), s.penPresets()[1].id);
        QVERIFY(!t.find("penSetDelete")->isEnabled());
        QVERIFY(t.click("penSetCard-0"));
        QTRY_COMPARE(t.find("presetPen-2") != nullptr && t.find("presetPen-3") == nullptr, true);   // the pens of the chosen one
        QVERIFY(t.click("penSetDuplicate"));
        QCOMPARE(s.penPresets().size(), 3);
        QVERIFY(t.click("penSetDelete"));
        QVERIFY(t.click("penSetCard-0"));
        QVERIFY(t.click("penSetDelete"));
        QCOMPARE(s.penPresets().size(), 1);
        QVERIFY(s.defaultPenPreset() != first);
        QCOMPARE(defaultChanges, 1);
        QCOMPARE(backgroundChanges, 0);
        QCOMPARE(s.defaultBackgroundPreset(), background);

        QVERIFY(t.click("settingsBack"));
        QVERIFY(t.click("newBoard"));
        QTRY_VERIFY(t.session());
        QCOMPARE(int(t.doc().style().pattern), 0);
        QCOMPARE(t.session()->pens().size(), 10);
        NO_WARNINGS;
    }
    // Any background with any pens.
    void boardFromChosenPresets_data() {
        QTest::addColumn<int>("background");
        QTest::addColumn<int>("pens");
        QTest::newRow("defaults") << -1 << -1;
        QTest::newRow("other background") << 1 << -1;
        QTest::newRow("other pens") << -1 << 1;
        QTest::newRow("both") << 1 << 1;
    }
    void boardFromChosenPresets() {
        QFETCH(int, background);
        QFETCH(int, pens);
        UiTest t;
        ISettings& s = *t.services.settings;
        s.setBackgroundPresets(s.backgroundPresets() << BackgroundPreset{newId(), "Dark", {0xff202020, Pattern::None, 32}});
        s.setPenPresets(s.penPresets() << PenPreset{newId(), "One pen", {s.penPresets()[0].pens[0]}});
        QVERIFY(t.click("choosePreset"));
        QVERIFY(t.opened("presetMenu"));
        if (background >= 0) QVERIFY(t.click(QStringLiteral("newBackground-%1").arg(background)));
        if (pens >= 0) QVERIFY(t.click(QStringLiteral("newPens-%1").arg(pens)));
        QVERIFY(!t.session());                                          // choosing alone creates nothing
        QVERIFY(t.click("createFromPresets"));
        QTRY_VERIFY(t.session());
        QCOMPARE(t.doc().style().background, background == 1 ? 0xff202020u : 0xffffffffu);
        QCOMPARE(t.session()->pens().size(), pens == 1 ? 1 : 3);
        NO_WARNINGS;
    }
    // Inside a board: each kind on its own, at once.
    void changePresetsOfOpenBoard() {
        UiTest t;
        ISettings& s = *t.services.settings;
        const BoardStyle dark{0xff202020, Pattern::Grid, 48};
        s.setBackgroundPresets(s.backgroundPresets() << BackgroundPreset{newId(), "Dark", dark});
        const auto usual = s.penPresets()[0].pens;
        PenProfile chalk{newId(), "Chalk", Texture::Pencil, 6, 0xffffffff};
        s.setPenPresets(s.penPresets() << PenPreset{newId(), "Chalk", {chalk}} << PenPreset{newId(), "Same again", usual});
        QVERIFY(t.click("newBoard"));
        QTRY_VERIFY(t.session());
        t.settle();
        QObject* app = t.engine->singletonInstance<QObject*>("Whiteboard.Ui", "App");
        const auto background = [&] { return app->property("boardBackground").toInt(); };
        const auto pens = [&] { return app->property("boardPens").toInt(); };
        QCOMPARE(background(), 0);
        QCOMPARE(pens(), 0);                                             // the default one of two equal ones

        QVERIFY(t.click("pen-2"));                                      // a pen that the next preset does not have
        QVERIFY(t.click("boardPresets"));
        QVERIFY(t.opened("boardPresetPopup"));
        QCOMPARE(t.layoutProblems(), QString());
        QVERIFY(t.click("boardBackground-1"));
        QCOMPARE(t.doc().style(), dark);
        QCOMPARE(t.session()->pens(), usual);
        QCOMPARE(background(), 1);
        QVERIFY(t.click("boardPens-1"));                                // still open, so both can be chosen
        QCOMPARE(t.session()->pens(), QVector<PenProfile>{chalk});
        QCOMPARE(t.doc().style(), dark);
        QCOMPARE(pens(), 1);
        QCOMPARE(t.router->context->pen.name, chalk.name);              // drawing goes on with a pen that exists
        QVERIFY(!t.find("message"));                                    // nothing was lost
        QVERIFY(t.click("boardPens-2"));
        QCOMPARE(pens(), 2);                                            // not the equal one
        QVERIFY(t.click("boardPens-1"));
        t.key(Qt::Key_Escape);
        t.settle();
        QVERIFY(!t.opened("boardPresetPopup"));

        QVERIFY(t.click("undo"));                                       // the background is one step
        QCOMPARE(int(t.doc().style().pattern), 0);
        QCOMPARE(background(), 0);
        QVERIFY(t.click("redo"));
        QCOMPARE(t.doc().style(), dark);

        // Pens changed on this board are in no preset: they can be brought back. The preset stays as it is.
        auto own = t.session()->pens();
        own[0].thickness = 11;
        t.session()->setPens(own);
        QCOMPARE(pens(), -1);
        QCOMPARE(s.penPresets()[1].pens[0].thickness, 6.f);
        QVERIFY(t.click("boardPresets"));
        QVERIFY(t.click("boardPens-0"));
        QCOMPARE(t.session()->pens(), usual);
        QVERIFY(t.find("messageAction"));
        QVERIFY(t.click("messageAction"));
        QCOMPARE(t.session()->pens(), own);
        QCOMPARE(pens(), -1);
        t.key(Qt::Key_Escape);
        t.settle();

        // Kept with the board; the defaults for new boards did not change.
        QVERIFY(t.click("back"));
        QTRY_VERIFY(t.find("home"));
        QVERIFY(t.openFirst());
        QCOMPARE(t.doc().style(), dark);
        QCOMPARE(t.session()->pens(), own);
        QCOMPARE(s.defaultBackgroundPreset(), s.backgroundPresets()[0].id);
        QCOMPARE(s.defaultPenPreset(), s.penPresets()[0].id);
        NO_WARNINGS;
    }
    void manyPresetsOnSmallBoard() {
        UiTest t({720, 480});
        ISettings& s = *t.services.settings;
        auto b = s.backgroundPresets();
        auto p = s.penPresets();
        for (int i = 0; i < 30; ++i) {
            b << BackgroundPreset{newId(), QStringLiteral("Background %1 with a very long name that does not fit").arg(i), {}};
            p << PenPreset{newId(), QStringLiteral("Pens %1").arg(i), {p[0].pens[0]}};
        }
        s.setBackgroundPresets(b);
        s.setPenPresets(p);
        QVERIFY(t.openBoard(emptyBoard("A very long title that does not fit beside the buttons")));
        QVERIFY(t.click("boardPresets"));
        QVERIFY(t.opened("boardPresetPopup"));
        QCOMPARE(t.layoutProblems(), QString());
        QVERIFY(t.click("boardPens-2"));
        QCOMPARE(t.session()->pens().size(), 1);
        NO_WARNINGS;
    }
    void manyPresetsFitTheMenu() {
        UiTest t({720, 480});
        ISettings& s = *t.services.settings;
        auto b = s.backgroundPresets();
        auto p = s.penPresets();
        for (int i = 0; i < 30; ++i) {
            b << BackgroundPreset{newId(), QStringLiteral("Background %1 with a very long name that does not fit").arg(i), {}};
            p << PenPreset{newId(), QStringLiteral("Pens %1").arg(i), p[0].pens};
        }
        s.setBackgroundPresets(b);
        s.setPenPresets(p);
        s.setDefaultPenPreset(p[25].id);
        QVERIFY(t.click("choosePreset"));
        QVERIFY(t.opened("presetMenu"));
        QCOMPARE(t.layoutProblems(), QString());
        QVERIFY(t.find("newPens-25"));                                  // scrolled to the default one
        QVERIFY(t.click("createFromPresets"));
        QTRY_VERIFY(t.session());
        NO_WARNINGS;
    }
    void values() {
        UiTest t;
        ISettings& s = *t.services.settings;
        QVERIFY(t.click("settings"));
        QVERIFY(t.click("scribble"));
        QVERIFY(!s.scribbleToErase());
        auto* sensitivity = t.find("scribbleSensitivity");
        QVERIFY(sensitivity && !sensitivity->isEnabled());
        QVERIFY(t.click("scribble"));
        QVERIFY(sensitivity->isEnabled());
        const QRectF choices = t.rect(sensitivity);
        t.clickAt({choices.left() + choices.width() * 5 / 6, choices.center().y()});
        QCOMPARE(s.scribbleSensitivity(), ScribbleSensitivity::High);
        const auto page = [&] { return t.grab().pixelColor(4, t.window->height() - 4).lightness(); };
        QVERIFY(page() > 200);
        s.setTheme(ThemeMode::Dark);                                    // everything changes at once
        t.settle();
        QVERIFY(page() < 60);
        QCOMPARE(QGuiApplication::styleHints()->colorScheme(), Qt::ColorScheme::Dark);
        QCOMPARE(t.find("theme")->property("value").toInt(), 2);
        t.clickAt(t.rect(t.find("theme")).center());                    // "Light"
        t.settle();
        QCOMPARE(int(s.theme()), int(ThemeMode::Light));
        QVERIFY(page() > 200);
        QVERIFY(t.click("thicknessPolicy"));
        t.key(Qt::Key_Down); t.key(Qt::Key_Return);
        QCOMPARE(int(s.thicknessPolicy()), int(ThicknessPolicy::Everything));
        QVERIFY(t.click("page-2"));
        QVERIFY(t.click("mouseTool"));
        t.key(Qt::Key_Down); t.key(Qt::Key_Return);
        QCOMPARE(int(s.mouseTool()), int(ToolId::Draw));
        s.setMouseTool(ToolId::Pan);                                    // from outside: shown at once
        QCOMPARE(t.find("mouseTool")->property("currentIndex").toInt(), 3);
        QVERIFY(t.click("penButton2"));
        t.key(Qt::Key_Down); t.key(Qt::Key_Return);
        QCOMPARE(int(s.penButton2()), int(PenAction::Erase));
        // the display of pen buttons
        t.router->press(1);
        QCOMPARE(t.find("buttonTest")->property("seen").toInt(), 1);
        t.router->press(2);
        QCOMPARE(t.find("buttonTest")->property("seen").toInt(), 2);
        QVERIFY(t.click("page-3"));
        QVERIFY(t.click("exportPattern"));
        QVERIFY(s.exportPattern());
        // folder
        QVERIFY(t.click("page-0"));
        QObject* app = t.engine->singletonInstance<QObject*>("Whiteboard.Ui", "App");
        QMetaObject::invokeMethod(app, "setFolder", Q_ARG(QUrl, QUrl::fromLocalFile("D:/Boards")), Q_ARG(bool, true));
        QCOMPARE(t.library->folders, QStringList("D:/Boards|move"));
        QVERIFY(t.click("page-4"));
        QVERIFY(t.find("licenceText")->property("count").toInt() > 1);
        t.key(Qt::Key_Escape);
        t.settle();
        QVERIFY(t.find("home"));
        NO_WARNINGS;
    }
};
WB_TEST_MAIN(T)
#include "test_settings.moc"
