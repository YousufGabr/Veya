// The opening animation: it plays once, can be cut short, and leaves the start screen as it is without it.
// With WB_INTRO_FRAMES=<folder> and WB_INTRO_TIMES=<ms,ms,...> it saves pictures of these moments.
#include "UiTest.h"
#include <QDir>
#include <qt_windows.h>
using namespace wbtest;

class T : public QObject {
    Q_OBJECT
    static QQuickItem* intro(const UiTest& t) {
        auto* loader = t.window->findChild<QQuickItem*>(QStringLiteral("intro"));
        return loader ? loader->property("item").value<QQuickItem*>() : nullptr;
    }
    static void play(UiTest& t, QSize size = {1280, 800}) {
        t.start(size, {{QStringLiteral("intro"), true}});
        QVERIFY(intro(t));
        QTRY_VERIFY(intro(t)->property("started").toBool());
    }
    static void atRest(UiTest& t) {
        QTRY_VERIFY(!intro(t));
        t.settle(700);
        QQuickItem* home = t.find(QStringLiteral("home"));
        QVERIFY(home);
        QCOMPARE(home->property("markShown").toDouble(), 1.0);
        QCOMPARE(home->property("wordShown").toDouble(), 1.0);
        QVERIFY(t.find(QStringLiteral("card")));
        QCOMPARE(t.layoutProblems(), QString());
        NO_WARNINGS;
    }
private slots:
    void initTestCase() {
        UiTest t;
        t.start({1280, 800}, {{QStringLiteral("intro"), true}});
        BOOL on = TRUE;
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0);
        NO_WARNINGS;
        QCOMPARE(intro(t) != nullptr, on == TRUE);
        if (!on) QSKIP("Windows is set to show no animations");
    }
    void playsToTheEnd() {
        UiTest t;
        t.library->add(emptyBoard(), {});
        play(t);
        QTRY_VERIFY_WITH_TIMEOUT(!intro(t), 9000);
        atRest(t);
        QVERIFY(t.openFirst());                 // and the start screen works
    }
    void aClickEndsIt() {
        UiTest t;
        t.library->add(emptyBoard(), {});
        play(t);
        t.settle(900);
        t.clickAt({700, 400});
        atRest(t);
        QVERIFY(!t.session());                  // the click did not go through to a card
    }
    void aKeyEndsIt() {
        UiTest t;
        t.library->add(emptyBoard(), {});
        play(t);
        t.key(Qt::Key_Escape);
        atRest(t);
    }
    void lands() {                              // on the logo of the start screen, in every size of window
        for (const QSize size : {QSize(1280, 800), QSize(720, 480), QSize(1900, 700)}) {
            UiTest t;
            play(t, size);
            QQuickItem* i = intro(t);
            i->setProperty("running", false);
            i->setProperty("time", 5869.0);
            QCoreApplication::processEvents();
            QQuickItem* mark = t.find(QStringLiteral("introMark"));
            QQuickItem* goal = t.find(QStringLiteral("home"))->property("landing").value<QQuickItem*>();
            QVERIFY(mark && goal);
            const QRectF a = t.rect(mark), b = t.rect(goal);
            QVERIFY2(std::abs(a.x() - b.x()) < 2 && std::abs(a.y() - b.y()) < 2 && std::abs(a.height() - b.height()) < 2,
                     qPrintable(QStringLiteral("%1,%2 %3 / %4,%5 %6").arg(a.x()).arg(a.y()).arg(a.height()).arg(b.x()).arg(b.y()).arg(b.height())));
            NO_WARNINGS;
        }
    }
    void pictures() {
        const QString to = qEnvironmentVariable("WB_INTRO_FRAMES");
        if (to.isEmpty()) QSKIP("only on request");
        UiTest t;
        for (int n = 0; n < 3; ++n) t.library->add(emptyBoard(QStringLiteral("Board %1").arg(n + 1)), {});
        play(t, {1280, 720});
        QQuickItem* i = intro(t);
        i->setProperty("running", false);
        for (const QString& s : qEnvironmentVariable("WB_INTRO_TIMES").split(u',')) {
            i->setProperty("time", s.toDouble());
            t.settle(30);
            QVERIFY(t.window->grabWindow().save(QDir(to).filePath(s.rightJustified(5, u'0') + ".png")));
        }
    }
};
WB_TEST_MAIN(T)
#include "test_intro.moc"
