// Time spent in this module while dragging 1,000 selected objects. The figures that count come from a Release build.
#include "EditTest.h"
#include <QElapsedTimer>
using namespace edittest;

class T : public QObject {
    Q_OBJECT
private slots:
    void dragging_data() {
        QTest::addColumn<int>("x"); QTest::addColumn<int>("y");
        QTest::newRow("move") << 9 << 9;
        QTest::newRow("rotate") << 0 << 0;
        QTest::newRow("resize") << 1 << 1;
        QTest::newRow("resize one side") << 1 << 0;
    }
    void dragging() {
        QFETCH(int, x); QFETCH(int, y);
        auto s = wbtest::handwriting(5000);
        EditBoard b(s);
        QSet<ObjectId> ids;
        for (int i = 0; i < 1000; ++i) ids.insert(s.objects[i]->id);
        b.selection.set(ids);
        b.spy.setView({b.spy.frame->center, 0.1}, false);
        const auto t = b.services.newTool(ToolId::Select);
        const QPointF from = x == 9 ? b.spy.frame->center : b.handle(x, y);
        b.send(*t, Phase::Press, from);
        b.spy.forward = false;
        QVector<double> ms;
        QElapsedTimer clock;
        for (int i = 0; i < 300; ++i) {
            const QPointF p = from + QPointF(80 + i, 40 + i * 0.7);
            clock.start();
            b.send(*t, Phase::Move, p);
            ms << clock.nsecsElapsed() / 1e6;
        }
        clock.start();
        b.send(*t, Phase::Release, from + QPointF(400, 260));
        const double release = clock.nsecsElapsed() / 1e6;
        std::sort(ms.begin(), ms.end());
        qInfo("%s: median %.3f ms, 99%% %.3f ms, longest %.3f ms, release with the document's work %.1f ms",
              QTest::currentDataTag(), ms[150], ms[297], ms[299], release);
        QVERIFY(b.doc().canUndo());
        QCOMPARE_LT(ms[150], 2.0);
    }
};
WB_TEST_MAIN(T)
#include "test_speed.moc"
