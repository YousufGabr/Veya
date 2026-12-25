#include "StorageTest.h"
using namespace wb;
using namespace wbtest;
class T : public QObject {
    Q_OBJECT
private slots:
    void tenThousandStrokes() {
        Place p;
        QUuid id;
        const auto board = handwriting(10000);
        { App a(p); id = a.add(board); }
        for (const char* what : {"first opening of the day, with check", "second opening"}) {
            App a(p);
            QElapsedTimer t; t.start();
            const auto s = a.open(id);
            const auto ms = t.elapsed();
            qInfo("%s: %lld ms", what, ms);
            QVERIFY(s);
            QCOMPARE(s->document().count(), 10000);
            QVERIFY(ms < 1000);
        }
    }
    void listOf200Boards() {
        Place p;
        { App a(p); for (int i = 0; i < 200; ++i) a.create(QStringLiteral("Board %1").arg(i)); }
        App a(p);
        QElapsedTimer t; t.start();
        QCOMPARE(a.library.boards().size(), 200);
        qInfo("list: %lld ms", t.elapsed());
        QVERIFY(t.elapsed() < 1000);
    }
    void changesDoNotBlock() {
        Place p;
        App a(p);
        const auto s = a.open(a.add(handwriting(10000)));
        QElapsedTimer t; t.start();
        for (int i = 0; i < 200; ++i) addStroke(s->document(), i);
        qInfo("200 changes: %lld ms", t.elapsed());
        QVERIFY(t.elapsed() < 1000);
        QVERIFY(s->flush(20000));
    }
};
WB_TEST_MAIN(T)
#include "test_speed.moc"
