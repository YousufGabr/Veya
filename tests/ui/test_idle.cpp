// Nothing is drawn while nothing happens.
#include "UiTest.h"
using namespace wbtest;

class T : public QObject {
    Q_OBJECT
    int framesIn10s(UiTest& t) {
        t.settle(1500);
        std::atomic<int> n = 0;
        const auto c = connect(t.window, &QQuickWindow::frameSwapped, this, [&] { ++n; }, Qt::DirectConnection);
        QTest::qWait(10000);
        disconnect(c);
        return n;
    }
private slots:
    void home() {
        UiTest t;
        t.library->add(emptyBoard(), {});
        QCOMPARE(framesIn10s(t), 0);
    }
    void board() {
        UiTest t;
        AssetMap a;
        QVERIFY(t.openBoard(oneOfEach(a), a));
        t.drag({600, 500}, {620, 520});
        QCOMPARE(framesIn10s(t), 0);
    }
};
WB_TEST_MAIN(T)
#include "test_idle.moc"
