// Names for screen readers, keyboard reach, contrast.
#include "UiTest.h"
using namespace wbtest;

class T : public QObject {
    Q_OBJECT
private slots:
    void home() {
        UiTest t;
        t.library->add(emptyBoard("One"), {});
        t.settle();
        QCOMPARE(t.named(t.window->contentItem()), QString());
        // Cards are reached with the arrow keys and their menu through keys of its own.
        QCOMPARE(t.unreached(t.find("home"), [](QQuickItem* i) { return i->objectName().startsWith("card"); }), QString());
        NO_WARNINGS;
    }
    void board() {
        UiTest t;
        BoardSnapshot s = emptyBoard();
        s.objects = {note({0, 0}, "Hello"), stroke({-100, 0}, {-200, 0})};
        QVERIFY(t.openBoard(s));
        t.selection().set({s.objects[0]->id, s.objects[1]->id});
        t.settle();
        QCOMPARE(t.named(t.window->contentItem()), QString());
        QCOMPARE(t.unreached(t.window->contentItem()), QString());
        const QList<std::pair<const char*, const char*>> popups{{"pen-0", "penPopup"}, {"background", "backgroundPopup"}, {"boardPresets", "boardPresetPopup"}, {"tool-shapes", "shapesPopup"},
                                                                {"tool-note", "notePopup"}, {"tool-insert", "insertPopup"}, {"export", "exportDialog"}};
        for (const auto& [opener, popup] : popups) {
            QVERIFY(t.click(opener));
            if (!t.opened(popup)) QVERIFY(t.click(opener));
            QVERIFY2(t.opened(popup), popup);
            auto* content = t.popup(popup)->property("contentItem").value<QQuickItem*>();
            QCOMPARE(t.named(content), QString());
            const QString left = t.unreached(content);
            QVERIFY2(left.isEmpty(), qPrintable(QString(popup) + ": " + left));
            t.key(Qt::Key_Escape);
            t.settle();
            QVERIFY2(!t.opened(popup), popup);
        }
        NO_WARNINGS;
    }
    void settings() {
        UiTest t;
        QVERIFY(t.click("settings"));
        for (int i = 0; i < 5; ++i) {
            QVERIFY(t.click(QStringLiteral("page-%1").arg(i)));
            QCOMPARE(t.named(t.window->contentItem()), QString());
            const QString left = t.unreached(t.window->contentItem());
            QVERIFY2(left.isEmpty(), qPrintable(QString::number(i) + ": " + left));
        }
        NO_WARNINGS;
    }
    void contrast_data() { QTest::addColumn<bool>("dark"); QTest::newRow("light") << false; QTest::newRow("dark") << true; }
    void contrast() {
        QFETCH(bool, dark);
        UiTest t({1200, 760}, {}, dark);
        QObject* theme = nullptr;
        {
            QQmlComponent c(t.engine.get());
            c.setData("import QtQuick\nimport 'qrc:/wb/ui/'\nQtObject { property var t: Theme }", {});
            std::unique_ptr<QObject> o(c.create());
            QVERIFY2(o, qPrintable(c.errorString()));
            theme = o->property("t").value<QObject*>();
        }
        QVERIFY(theme);
        QCOMPARE(theme->property("dark").toBool(), dark);
        const auto light = [](QColor c) {
            const auto f = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
            return 0.2126 * f(c.redF()) + 0.7152 * f(c.greenF()) + 0.0722 * f(c.blueF());
        };
        const auto check = [&](const char* text, QColor back) {
            const QColor c = *text == '#' ? QColor(text) : theme->property(text).value<QColor>();
            const double a = light(c), b = light(back), r = (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
            QVERIFY2(r >= 4.5, qPrintable(QStringLiteral("%1 on %2: %3").arg(text, back.name()).arg(r)));
        };
        const auto col = [&](const char* n) { return theme->property(n).value<QColor>(); };
        check("text", col("surface")); check("text", col("pressed")); check("subtle", col("surface")); check("subtle", col("page")); check("subtle", col("hover"));
        check("accentText", col("accent")); check("dangerText", col("danger")); check("#ffffff", col("tip")); check("accent", col("raised")); check("text", col("page")); check("subtle", col("raised")); check("danger", col("surface")); check("accent", col("accentSoft")); check("accent", col("surface"));
    }
};
WB_TEST_MAIN(T)
#include "test_access.moc"
