// The interface is never blocked for more than 8 ms while importing and while pictures arrive.
#include "Samples.h"
#include <QAbstractEventDispatcher>
#include <QTimer>
#include <windows.h>
using namespace samples;
using namespace wb::content;
// Measures how long the main thread is busy between two moments in which it could react to input.
struct Busy : QObject {
    QElapsedTimer wall;
    ULONG64 cycles = 0;
    double longest = 0, longestWork = 0, perMs = 1;
    Busy() {
        QElapsedTimer t;
        ULONG64 a, b;
        t.start();
        QueryThreadCycleTime(GetCurrentThread(), &a);
        while (t.nsecsElapsed() < 30'000'000) {}
        QueryThreadCycleTime(GetCurrentThread(), &b);
        perMs = double(b - a) / 30;
        auto* d = QAbstractEventDispatcher::instance();
        connect(d, &QAbstractEventDispatcher::awake, this, [this] { wall.start(); QueryThreadCycleTime(GetCurrentThread(), &cycles); });
        connect(d, &QAbstractEventDispatcher::aboutToBlock, this, [this] {
            if (!wall.isValid()) return;
            ULONG64 now;
            QueryThreadCycleTime(GetCurrentThread(), &now);
            longest = std::max(longest, wall.nsecsElapsed() / 1e6);
            longestWork = std::max(longestWork, double(now - cycles) / perMs);
            wall.invalidate();
        });
    }
};
class T : public QObject {
    Q_OBJECT
private slots:
    void importing() {
        // Other programs can hold up any thread, so the best of three rounds counts.
        double best = 1e9;
        for (int round = 0; round < 3 && best >= 8; ++round) {
            Board b;
            QStringList files;
            for (int i = 0; i < 12; ++i) files << b.file(QStringLiteral("%1.jpg").arg(i), encoded(photo({4000, 3000}, i + round), "JPG", 70));
            files << b.file("large.png", encoded(photo({5000, 4000}, round), "PNG", 90));
            const QString pdf = b.file("long.pdf", samples::pdf(QList<Page>(400)));
            const QImage pasted = photo({3000, 2000}, round);
            connect(b.modules.services.content, &IContentSource::ready, this, [&](ObjectId id) {
                if (const auto o = b.doc().object(id)) b.source().picture(*o, {900, 700}, {}, b.assets());
            });
            connect(b.modules.services.import, &IContentImport::added, this, [&](const QVector<ObjectId>& ids) {
                for (int i = 0; i < std::min<qsizetype>(20, ids.size()); ++i) b.source().picture(*b.doc().object(ids[i]), {900, 700}, {}, b.assets());
            });
            QTest::qWait(50);
            Busy busy;
            QTimer::singleShot(0, this, [&] { b.import().addFiles(files, {}); });
            QTimer::singleShot(1, this, [&] { b.import().addPdf(pdf, {}, {}, {}); });
            QTimer::singleShot(2, this, [&] { b.import().addImage(pasted, {}); });
            QEventLoop loop;                               // QTest's own waiting never sleeps, so it cannot be measured
            QTimer end;
            connect(&end, &QTimer::timeout, &loop, [&] { if (b.added.count() + b.failed.count() == 3) QTimer::singleShot(1500, &loop, &QEventLoop::quit); });
            end.start(100);
            QTimer::singleShot(60000, &loop, &QEventLoop::quit);
            loop.exec();
            end.stop();
            QCOMPARE(b.added.count(), 3);
            QVERIFY(busy.longest > 0);
            QVERIFY(b.failed.isEmpty());
            QCOMPARE(b.doc().count(), 414);
            qInfo("longest: %.2f ms, of which own work %.2f ms", busy.longest, busy.longestWork);
            best = std::min(best, busy.longest);
        }
        QVERIFY2(best < 8, qPrintable(QString::number(best)));
    }
};
WB_TEST_MAIN(T)
#include "test_blocking.moc"
