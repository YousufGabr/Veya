// Settings and presets.
#include "UiTest.h"
#include <QStyleHints>
using namespace wbtest;

class T : public QObject {
    Q_OBJECT
private slots:
    void presets() {
        UiTest t;
        ISettings& s = *t.services.settings;
        const QUuid first = s.defaultPreset();
        QVERIFY(t.click("settings"));
        QVERIFY(t.click("page-1"));
        QVERIFY(!t.find("presetDelete")->isEnabled());                 // the default one
        QObject* prefs = t.engine->singletonInstance<QObject*>("Whiteboard.Ui", "Prefs");
        bool ok = true;
        QMetaObject::invokeMethod(prefs, "removePreset", Q_RETURN_ARG(bool, ok));
        QVERIFY(!ok);
        // The storage refuses a list without the default preset, so none may ever be sent; only
        // "Make default" changes the default.
        int defaultChanges = 0;
        connect(&s, &ISettings::changed, this, [&](const QString& k) { defaultChanges += k == u"defaultPreset"; });
        QVERIFY(t.click("presetAdd"));
        QCOMPARE(s.presets().size(), 2);
        QVERIFY(t.click("presetName"));
        t.key(Qt::Key_A, Qt::ControlModifier);
        t.type("Maths");
        t.key(Qt::Key_Return);
        QCOMPARE(s.presets()[1].name, QStringLiteral("Maths"));
        QVERIFY(QMetaObject::invokeMethod(t.find("pattern"), "chosen", Q_ARG(QVariant, 2)));
        QCOMPARE(int(s.presets()[1].style.pattern), 2);
        QCOMPARE(int(s.presets()[0].style.pattern), 0);
        QVERIFY(t.click("presetAddPen"));
        QCOMPARE(s.presets()[1].pens.size(), 4);
        QCOMPARE(s.presets()[0].pens.size(), 3);
        QVERIFY(t.click("presetPen-3"));
        QVERIFY(t.opened("presetPenPopup"));
        QVERIFY(t.click("penTexture3"));
        QCOMPARE(int(s.presets()[1].pens[3].texture), 3);
        QVERIFY(t.click("penDelete"));
        QCOMPARE(s.presets()[1].pens.size(), 3);
        for (int i = 0; i < 9; ++i) if (auto* b = t.find("presetAddPen"); b->isEnabled()) QMetaObject::invokeMethod(b, "clicked");
        QCOMPARE(s.presets()[1].pens.size(), 10);
        QVERIFY(!t.find("presetAddPen")->isEnabled());

        QVERIFY(t.click("presetDefault"));
        QCOMPARE(s.defaultPreset(), s.presets()[1].id);
        QVERIFY(!t.find("presetDelete")->isEnabled());
        QVERIFY(t.click("presetCard-0"));
        QVERIFY(t.find("presetDelete")->isEnabled());
        QVERIFY(t.click("presetDuplicate"));
        QCOMPARE(s.presets().size(), 3);
        QVERIFY(t.click("presetDelete"));
        QVERIFY(t.click("presetCard-0"));
        QVERIFY(t.click("presetDelete"));
        QCOMPARE(s.presets().size(), 1);
        QVERIFY(s.defaultPreset() != first);
        QCOMPARE(defaultChanges, 1);

        // A new board takes the preset over.
        QVERIFY(t.click("settingsBack"));
        QVERIFY(t.click("newBoard"));
        QTRY_VERIFY(t.session());
        QCOMPARE(int(t.doc().style().pattern), 2);
        QCOMPARE(t.session()->pens().size(), 10);
        NO_WARNINGS;
    }
    void boardFromChosenPreset() {
        UiTest t;
        auto v = t.services.settings->presets();
        Preset p = v[0];
        p.id = newId(); p.name = "Dark"; p.style.background = 0xff202020;
        t.services.settings->setPresets({v[0], p});
        QVERIFY(t.click("choosePreset"));
        QVERIFY(t.click("preset-1"));
        QTRY_VERIFY(t.session());
        QCOMPARE(t.doc().style().background, 0xff202020u);
        NO_WARNINGS;
    }
    void values() {
        UiTest t;
        ISettings& s = *t.services.settings;
        QVERIFY(t.click("settings"));
        QVERIFY(t.click("scribble"));
        QVERIFY(!s.scribbleToErase());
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
