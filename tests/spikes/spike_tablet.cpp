// Does a window event filter get tablet events before Qt Quick, and does accepting them stop mouse events?
#include "TabletSim.h"
#include "TestMain.h"
#include <QQuickItem>
#include <QQuickView>
struct Filter : QObject {
    int tablet = 0, mouse = 0; bool accept = true;
    bool eventFilter(QObject*, QEvent* e) override {
        if (e->type() == QEvent::TabletPress || e->type() == QEvent::TabletMove || e->type() == QEvent::TabletRelease) {
            ++tablet;
            if (accept) { e->accept(); return true; }
            e->ignore();
            return true;
        }
        if (e->type() == QEvent::MouseButtonPress) ++mouse;
        return false;
    }
};
class T : public QObject {
    Q_OBJECT
private slots:
    void filter() {
        QQuickView v;
        v.resize(300, 200);
        QVERIFY(wbtest::showTestWindow(v));
        Filter f;
        v.installEventFilter(&f);
        wbtest::TabletSim pen(&v);
        pen.proximity(true);
        pen.stroke({{10, 10}, {20, 20}, {30, 30}});
        QTest::qWait(50);
        qInfo() << "accepted: tablet" << f.tablet << "mouse" << f.mouse;
        QVERIFY(f.tablet >= 4);
        QCOMPARE(f.mouse, 0);
        f.accept = false; f.tablet = 0;
        pen.stroke({{10, 10}, {20, 20}});
        QTest::qWait(50);
        qInfo() << "ignored: tablet" << f.tablet << "mouse" << f.mouse;
        QVERIFY(f.tablet >= 3);
        QCOMPARE(f.mouse, 1);
    }
};
WB_TEST_MAIN(T)
#include "spike_tablet.moc"
