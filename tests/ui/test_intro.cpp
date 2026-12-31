// The opening animation: it plays once, can be cut short, and leaves the start screen as it is without it.
// With WB_INTRO_FRAMES=<folder> and WB_INTRO_TIMES=<ms,ms,...> it saves pictures of these moments,
// with WB_INTRO_LARGE=1 in a large window.
#include "UiTest.h"
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QMutex>
#include <QScreen>
#include <QTimer>
#include <array>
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
        QCOMPARE(home->property("brandShown").toDouble(), 1.0);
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
    void canBeTurnedOff() {
        UiTest t;
        t.library->add(emptyBoard(), {});
        t.start({1280, 800});
        QVERIFY(t.services.settings->startupAnimation());
        QVERIFY(t.click("settings"));
        QVERIFY(t.click("page-0"));
        QVERIFY(t.click("startupAnimation"));
        QVERIFY(!t.services.settings->startupAnimation());
        QVERIFY(t.click("settingsBack"));
        t.start({1280, 800}, {{QStringLiteral("intro"), true}});            // the next start
        QVERIFY(!intro(t));
        atRest(t);
        QVERIFY(t.click("settings"));
        QVERIFY(t.click("page-0"));
        QVERIFY(t.click("startupAnimation"));
        QVERIFY(t.services.settings->startupAnimation());
        QVERIFY(!intro(t));                     // turned on again it waits for the next start
        QVERIFY(t.click("settingsBack"));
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
            i->setProperty("time", i->property("lands").toDouble() - 1);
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
    void pace() {                               // with WB_INTRO_PACE=1: how evenly the pictures follow each other
        if (qEnvironmentVariableIsEmpty("WB_INTRO_PACE")) QSKIP("only on request");
        UiTest t;
        for (int n = 0; n < 8; ++n) t.library->add(emptyBoard(QStringLiteral("Board %1").arg(n + 1)), {});
        QElapsedTimer clock;
        QMutex guard;
        QVector<std::array<double, 2>> frames;  // when a picture was shown, and which moment of the animation it shows
        std::atomic<double> moment = 0;
        // Wholly on the screen, unlike in the other tests: Windows does not hold hidden pictures back until the screen is ready.
        t.engine = std::make_unique<QQmlApplicationEngine>();
        t.engine->setInitialProperties({{QStringLiteral("intro"), true}, {QStringLiteral("visible"), false}});
        t.engine->load(QUrl(QStringLiteral("qrc:/wb/ui/Main.qml")));
        t.window = qobject_cast<QQuickWindow*>(t.engine->rootObjects().value(0));
        QVERIFY(t.window);
        t.window->setFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus | Qt::WindowStaysOnTopHint);
        t.window->setGeometry(QRect(t.window->screen()->availableGeometry().topLeft() + QPoint(60, 60), QSize(1280, 720)));
        clock.start();
        t.window->show();
        QVERIFY(intro(t));
        connect(t.window, &QQuickWindow::beforeSynchronizing, t.window, [&] { if (QQuickItem* now = intro(t)) moment = now->property("time").toDouble(); }, Qt::DirectConnection);
        connect(t.window, &QQuickWindow::frameSwapped, t.window, [&] { QMutexLocker l(&guard); frames.append({clock.nsecsElapsed() / 1e6, moment}); }, Qt::DirectConnection);
        // A loop of its own, because the waiting of Qt Test sleeps between the events, and that would be measured.
        QEventLoop loop;
        connect(intro(t), SIGNAL(finished()), &loop, SLOT(quit()));
        QTimer::singleShot(12000, &loop, &QEventLoop::quit);
        loop.exec();
        QTRY_VERIFY(!intro(t));
        disconnect(t.window, nullptr, t.window, nullptr);
        QMutexLocker l(&guard);
        const double normal = 1000 / t.window->screen()->refreshRate();
        int late = 0;
        double worst = 0;
        for (qsizetype n = 1; n < frames.size(); ++n) {
            const double gap = frames[n][0] - frames[n - 1][0], step = frames[n][1] - frames[n - 1][1];
            worst = std::max(worst, gap);
            if (gap < 1.6 * normal && step < 1.6 * normal) continue;
            ++late;
            qInfo("at %5.0f ms: %5.1f ms between pictures, the animation went on by %5.1f ms", frames[n][1], gap, step);
        }
        qInfo("%lld pictures, %d late, the longest wait %.1f ms, normal %.1f ms", qlonglong(frames.size()), late, worst, normal);
    }
    void pictures() {
        const QString to = qEnvironmentVariable("WB_INTRO_FRAMES");
        if (to.isEmpty()) QSKIP("only on request");
        UiTest t;
        for (int n = 0; n < 3; ++n) t.library->add(emptyBoard(QStringLiteral("Board %1").arg(n + 1)), {});
        play(t, qEnvironmentVariableIsSet("WB_INTRO_LARGE") ? QSize(1900, 1000) : QSize(1280, 720));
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
