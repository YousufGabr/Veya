// Damaged and truncated files: an error with the offer of a backup, and never a crash or a changed file.
#include "StorageTest.h"
using namespace wb;
using namespace wbtest;
class T : public QObject {
    Q_OBJECT
    struct Fixture {
        Place p;
        App a{p};
        AssetMap assets;
        BoardSnapshot board = oneOfEach(assets);
        QUuid id;
        QString file = p.file(QStringLiteral("One of each"));
        QByteArray good;
        Fixture() {
            for (const auto& o : handwriting(120).objects) board.objects << o;
            id = a.add(board, assets);
            { a.open(id); }                     // makes the backup
            good = bytes(file);
        }
    };
private slots:
    void truncated() {
        Fixture f;
        QRandomGenerator r(1);
        QVector<qsizetype> sizes{0, 1, 99, 100, 4096, f.good.size() / 2, f.good.size() - 4096, f.good.size() - 1};
        for (int i = 0; i < 20; ++i) sizes << r.bounded(int(f.good.size()));
        for (const auto n : sizes) {
            const QByteArray cut = f.good.left(n);
            QVERIFY(setBytes(f.file, cut));
            f.a.library.rescan();
            QCOMPARE(f.a.library.boards().size(), 1);
            QCOMPARE(f.a.library.boards()[0].title, QStringLiteral("One of each"));
            const auto x = f.a.library.open(f.id);
            QVERIFY2(!x.session && x.problem == OpenProblem::Damaged, qPrintable(QStringLiteral("%1 %2").arg(n).arg(x.error)));
            QVERIFY2(x.error.contains(QStringLiteral("backup from")), qPrintable(x.error));
            QCOMPARE(bytes(f.file), cut);
        }
        // Also after a restart, when only the index knows which board this was.
        App b(f.p);
        QCOMPARE(b.library.open(f.id).problem, OpenProblem::Damaged);
        QVERIFY(b.library.newestBackup(f.id));
        const auto back = b.library.restoreBackup(f.id);
        QVERIFY2(back, qPrintable(back.error));
        QCOMPARE(*back.value, f.id);
        QCOMPARE(b.open(f.id)->document().count(), int(f.board.objects.size()));
        const auto files = f.p.files(f.p.boards());
        QCOMPARE(files.size(), 2);                                    // the damaged file is kept beside it
        QCOMPARE(b.library.boards().size(), 1);
        QVERIFY(files.filter(QStringLiteral("-damaged")).size() == 1);
    }
    void noise() {
        Fixture f;
        QRandomGenerator r(7);
        int refused = 0, opened = 0, reported = 0;
        for (int i = 0; i < 300; ++i) {
            QByteArray b = f.good;
            const int kind = r.bounded(3), n = kind == 0 ? 1 : 1 + r.bounded(40);
            if (kind == 2) {                                          // a whole block
                const int at = r.bounded(int(b.size() / 512)) * 512;
                for (int k = 0; k < 512; ++k) b[at + k] = char(r.bounded(256));
            } else for (int k = 0; k < n; ++k) b[r.bounded(int(kind ? b.size() : 4096))] = char(r.bounded(256));
            QVERIFY(setBytes(f.file, b));
            f.a.library.rescan();
            const auto boards = f.a.library.boards();
            QCOMPARE(boards.size(), 1);
            const auto x = f.a.library.open(boards[0].id);
            if (x.session) {
                ++opened;
                reported += !x.error.isEmpty();
                QVERIFY(x.session->document().count() <= int(f.board.objects.size()));
                addStroke(x.session->document(), 1);
                x.session->flush(5000);
            } else {
                ++refused;
                QVERIFY(x.problem == OpenProblem::Damaged || x.problem == OpenProblem::Failed);
                QVERIFY(!x.error.isEmpty());
                QVERIFY(bytes(f.file) == b);
            }
            if (boards[0].id != f.id) { QFile::remove(f.file); f.a.library.rescan(); QVERIFY(setBytes(f.file, f.good)); f.a.library.rescan(); }
        }
        qInfo("%d refused, %d opened, %d of them with a message", refused, opened, reported);
        QVERIFY(refused > 50 && opened > 20);
    }
    void damagedLog() {
        Fixture f;
        {
            Helper h({QStringLiteral("hold"), f.p.dir.path(), f.id.toString()});
            QVERIFY(h.line("open").has_value());
            h.kill(); h.waitForFinished();
        }
        const QString log = f.file + QStringLiteral("-wal");
        const QByteArray b = bytes(f.file);
        QByteArray w = bytes(log);
        QVERIFY(w.size() > 1000);
        // SQLite ignores a log from the first damaged entry on. The board itself is complete.
        w[w.size() / 2] = char(w[w.size() / 2] ^ 0x55);
        QVERIFY(setBytes(log, w));
        { const auto s = f.a.open(f.id); QVERIFY(s); QVERIFY(s->document().count() >= int(f.board.objects.size())); }
        // Damaged board with a log: both stay as they are, and restoring keeps both.
        const QByteArray cut = b.left(b.size() / 2);
        QVERIFY(setBytes(f.file, cut));
        w[0] = 1;
        QVERIFY(setBytes(log, w));
        QCOMPARE(f.a.library.open(f.id).problem, OpenProblem::Damaged);
        QVERIFY(bytes(f.file) == cut && bytes(log) == w);
        QVERIFY(f.a.library.restoreBackup(f.id));
        QCOMPARE(f.a.open(f.id)->document().count(), int(f.board.objects.size()));
        QCOMPARE(f.p.files(f.p.boards()).filter(QStringLiteral("-damaged")).size(), 2);
    }
    void withoutBackup() {
        Place p;
        App a(p);
        const QUuid id = a.create(QStringLiteral("New"));
        QVERIFY(setBytes(p.file(QStringLiteral("New")), "x"));
        const auto r = a.library.open(id);
        QCOMPARE(r.problem, OpenProblem::Damaged);
        QVERIFY(r.error.contains(QStringLiteral("no backup")));
        QVERIFY(!a.library.newestBackup(id) && !a.library.restoreBackup(id));
        QCOMPARE(bytes(p.file(QStringLiteral("New"))), QByteArray("x"));
    }
};
WB_TEST_MAIN(T)
#include "test_damage.moc"
