// The writing process is ended at random moments. The file must open, with everything that was confirmed.
#include "StorageTest.h"
using namespace wb;
using namespace wbtest;
class T : public QObject {
    Q_OBJECT
private slots:
    void randomEnds() {
        QRandomGenerator random(QRandomGenerator::global()->generate());
        constexpr int Boards = 5, Rounds = 5;
        std::vector<std::unique_ptr<Place>> places;
        QVector<QUuid> ids;
        for (int i = 0; i < Boards; ++i) {
            places.push_back(std::make_unique<Place>());
            App a(*places.back());
            ids << a.create(QStringLiteral("Board"));
        }
        int leftLogs = 0, total = 0;
        for (int round = 0; round < Rounds; ++round) {
            std::vector<std::unique_ptr<Helper>> running;
            for (int i = 0; i < Boards; ++i)
                running.push_back(std::make_unique<Helper>(QStringList{QStringLiteral("write"), places[size_t(i)]->dir.path(), ids[i].toString()}));
            for (int i = 0; i < Boards; ++i) {
                Helper& h = *running[size_t(i)];
                QVERIFY(h.line("ready").has_value());
                QTest::qSleep(random.bounded(400));
                h.kill();
                QVERIFY(h.waitForFinished());
                int confirmed = 0;
                for (const QByteArray& l : h.readAllStandardOutput().split('\n'))
                    if (l.startsWith("saved ") && l.endsWith('\r')) confirmed = l.mid(6).trimmed().toInt();
                Place& p = *places[size_t(i)];
                leftLogs += hasLog(p.file(QStringLiteral("Board")));
                App a(p);
                QCOMPARE(a.library.boards().size(), 1);
                const auto s = a.open(ids[i]);
                QVERIFY(s);
                Document& d = s->document();
                const int pairs = d.count() / 2;
                QCOMPARE(d.count() % 2, 0);
                QVERIFY2(pairs >= confirmed, qPrintable(QStringLiteral("%1 of %2").arg(pairs).arg(confirmed)));
                if (pairs) QCOMPARE(int(d.style().background & 0xffffff), pairs);
                QSet<int> seen;
                for (const auto& o : d.inOrder()) seen.insert(int(o->origin.x()) * 2 + (o->origin.y() > 50));
                QCOMPARE(seen.size(), pairs * 2);
                for (int k = 0; k < pairs * 2; ++k) QVERIFY(seen.contains(k));
                total += confirmed;
            }
        }
        qInfo("%d logs were left behind, %d confirmed steps", leftLogs, total);
        QVERIFY(leftLogs > Boards * Rounds / 2 && total > 100);   // otherwise nothing was tested
    }
};
WB_TEST_MAIN(T)
#include "test_kill.moc"
