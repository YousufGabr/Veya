// Damaged files give an error, or whatever can still be read. Never a crash, never a freeze.
#include "Reading.h"
#include "Samples.h"
using namespace samples;
using namespace wb::content;
class T : public QObject {
    Q_OBJECT
    struct File { QString name; QByteArray data; bool mustFail; };
    static QList<File> damaged(int seed) {
        QRandomGenerator r{quint32(seed)};
        const QImage i = photo({90 + r.bounded(100), 60 + r.bounded(100)}, seed);
        QByteArray gif = QByteArray::fromBase64("R0lGODlhAgACAIABAP8AAP///yH5BAEKAAEALAAAAAACAAIAAAICRF4AOw==");
        const QByteArray svg = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 9 9'><g fill='red'><path d='M1 1L8 8L2 7Z'/><circle cx='3' cy='3' r='2'/></g></svg>";
        const QList<std::pair<QString, QByteArray>> good{{"png", encoded(i, "PNG")}, {"jpg", encoded(i, "JPG")}, {"bmp", encoded(i, "BMP")}, {"gif", gif}, {"svg", svg},
            {"pdf", samples::pdf({{300, 300}, {200, 100, 90}})}, {"pdf", samples::pdf({{300, 300}}, "x")}};
        QList<File> out;
        for (const auto& [type, d] : good) {
            const bool pdf = type == u"pdf";                // PDFium repairs files whose end is missing
            const auto add = [&](const char* how, QByteArray x, bool mustFail) { out << File{QStringLiteral("%1-%2-%3.%4").arg(seed).arg(out.size()).arg(QLatin1String(how), type), std::move(x), mustFail}; };
            add("cut", d.first(4 + r.bounded(int(d.size()) - 8)), !pdf);
            QByteArray x = d;
            for (int k = 12; k < x.size(); ++k) x[k] = char(r.generate());
            add("noise", x, !(type == u"bmp" || type == u"gif" || type == u"jpg"));
            x = d;
            for (int k = 0; k < 1 + int(x.size()) / 200; ++k) x[r.bounded(int(x.size()))] = char(r.generate());
            add("flipped", x, false);
            x = d;
            const int from = r.bounded(int(x.size()) / 2), n = 1 + r.bounded(int(x.size()) / 3);
            for (int k = from; k < from + n; ++k) x[k] = 0;
            add("zeros", x, from < 2 && !pdf);
            x = d;
            x.remove(from, n);
            add("hole", x, false);
        }
        return out;
    }
private slots:
    void files_data() {
        QTest::addColumn<int>("seed");
        for (int i = 0; i < 9; ++i) QTest::addRow("%d", i) << i;     // 35 files each, 315 altogether
    }
    void files() {
        QFETCH(int, seed);
        Board b;
        const auto list = damaged(seed);
        QStringList paths;
        for (const auto& f : list) paths << b.file(f.name, f.data);
        int errors = 0, readable = 0;
        for (int i = 0; i < list.size(); ++i) {
            QElapsedTimer t;
            t.start();
            const auto before = b.added.count() + b.failed.count() + b.choice.count();
            b.import().addFiles({paths[i]}, {});
            QTRY_VERIFY2_WITH_TIMEOUT(b.added.count() + b.failed.count() + b.choice.count() > before, qPrintable(list[i].name), 10000);
            if (!b.choice.isEmpty()) {
                const auto c = b.choice.takeFirst();
                const auto n = b.added.count() + b.failed.count();
                b.import().addPdf(c[0].toString(), {}, c[2].toBool() ? "x" : "", {});
                QTRY_VERIFY2_WITH_TIMEOUT(b.added.count() + b.failed.count() > n, qPrintable(list[i].name), 10000);
            }
            const bool failed = !b.failed.isEmpty();
            errors += failed; readable += !failed;
            QVERIFY2(failed || !list[i].mustFail, qPrintable(list[i].name));
            if (failed) QVERIFY(!b.failed[0][0].toString().isEmpty());
            b.failed.clear(); b.added.clear();
            QVERIFY2(t.elapsed() < 5000, qPrintable(list[i].name));
        }
        for (const auto& o : b.doc().inOrder()) {
            QVERIFY(!finalPicture(b.source(), *o, b.assets(), {200, 200}).isNull());
            painted(b.source(), *o, b.assets(), {100, 100});
        }
        qInfo("%d errors, %d still readable", errors, readable);
        QVERIFY(errors >= 12);
    }
    void afterwardsEverythingStillWorks() {
        Board b;
        b.import().addFiles({b.file("good.png", encoded(photo({50, 50}), "PNG")), b.file("good.pdf", samples::pdf({{}}))}, {});
        QTRY_COMPARE(b.added.count(), 1);
        QTRY_COMPARE(b.choice.count(), 1);
        QVERIFY(b.failed.isEmpty());
    }
};
WB_TEST_MAIN(T)
#include "test_damage.moc"
