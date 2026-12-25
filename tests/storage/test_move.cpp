// Moving the boards to another folder, also when the app is ended in the middle.
#include "StorageTest.h"
using namespace wb;
using namespace wbtest;
class T : public QObject {
    Q_OBJECT
private slots:
    void interruptedTwice() {
        constexpr int N = 200;
        Place p;
        const QString to = p.dir.filePath(QStringLiteral("New place"));
        QHash<QUuid, QPair<QString, QByteArray>> expected;       // title, content of the file
        {
            App a(p);
            const auto big = handwriting(60);
            for (int i = 0; i < N; ++i) {
                BoardSnapshot b = big;
                b.boardId = {};
                b.title = QStringLiteral("Board %1").arg(i % 150);   // some names twice
                a.add(b);
            }
            for (const auto& b : a.library.boards()) expected.insert(b.id, {b.title, bytes(b.path)});
            QCOMPARE(expected.size(), N);
        }
        const auto check = [&](App& a) {
            const auto boards = a.library.boards();
            QCOMPARE(boards.size(), N);
            QSet<QUuid> ids;
            for (const auto& b : boards) {
                ids.insert(b.id);
                QVERIFY(expected.contains(b.id));
                QCOMPARE(b.title, expected[b.id].first);
                QVERIFY2(bytes(b.path) == expected[b.id].second, qPrintable(b.path));
            }
            QCOMPARE(ids.size(), N);
        };
        QRandomGenerator r(QRandomGenerator::global()->generate());
        for (int stop : {60, 40}) {
            Helper h({QStringLiteral("move"), p.dir.path(), to});
            QVERIFY(h.line("moved " + QByteArray::number(stop)).has_value());
            QTest::qSleep(r.bounded(20));
            h.kill();
            QVERIFY(h.waitForFinished());
            const auto oldFiles = p.files(p.boards()).size(), newFiles = p.files(to).size();
            qInfo("%lld files in the old folder, %lld in the new one", oldFiles, newFiles);
            QVERIFY(oldFiles > 0 && newFiles > 0);
            App a(p);
            QCOMPARE(a.library.folder(), to);
            check(a);
            if (QTest::currentTestFailed()) return;
            const QUuid id = a.library.boards().last().id;
            { const auto s = a.open(id); QVERIFY(s); }            // can be used at once
            expected[id].second = bytes(a.info(id).path);
        }
        App a(p);
        check(a);
        if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(p.files(p.boards()).isEmpty() && !a.library.moving(), 30000);
        check(a);
        QVERIFY(a.messages.isEmpty());
        QCOMPARE(p.files(to).size(), N);                          // nothing else is left there
        QVERIFY(!QFileInfo::exists(p.paths.moveFile()));
    }
    void stoppedBetweenCopyingAndRemoving() {
        Place p;
        const QString to = p.dir.filePath(QStringLiteral("To"));
        QUuid id, changedId;
        { App a(p); id = a.create(QStringLiteral("Same")); changedId = a.create(QStringLiteral("Changed")); }
        QVERIFY(QDir().mkpath(to));
        QVERIFY(QFile::copy(p.file(QStringLiteral("Same")), to + QStringLiteral("/Same.wboard")));
        QVERIFY(QFile::copy(p.file(QStringLiteral("Changed")), to + QStringLiteral("/Changed.wboard")));
        QVERIFY(setBytes(to + QStringLiteral("/Next.wboard-moving"), "half"));
        QVERIFY(changeMeta(to + QStringLiteral("/Changed.wboard"), {{QStringLiteral("modified"), 5}}).isEmpty());
        { Settings s(p.paths); s.setStorageFolder(to); }
        QVERIFY(setBytes(p.paths.moveFile(), "{\"from\": [\"./Boards\"]}"));
        App a(p);
        // Equal: the original goes. Different: both stay, as two boards.
        QCOMPARE(a.library.boards().size(), 3);
        QVERIFY(!QFileInfo::exists(p.file(QStringLiteral("Same"))));
        QTRY_VERIFY(p.files(p.boards()).isEmpty());
        QCOMPARE(a.library.boards().size(), 3);
        QVERIFY(a.info(id).id == id && a.info(changedId).id == changedId);
        QCOMPARE(p.files(to), (QStringList{QStringLiteral("Changed (2).wboard"), QStringLiteral("Changed.wboard"), QStringLiteral("Same.wboard")}));
    }
    void whileWorking() {
        Place p;
        const QString to = p.dir.filePath(QStringLiteral("To")), third = p.dir.filePath(QStringLiteral("Third"));
        App a(p);
        QVector<QUuid> ids;
        for (int i = 0; i < 40; ++i) ids << a.create(QStringLiteral("B%1").arg(i));
        auto s = a.open(ids[3]);
        QSignalSpy progress(&a.library, &IBoardLibrary::folderProgress);
        a.library.setFolder(to, true);
        QCOMPARE(a.library.folder(), to);
        QCOMPARE(a.library.boards().size(), 40);
        for (int i = 0; i < 40; i += 5) {
            const auto o = a.open(ids[i]);
            QVERIFY(o);
            addStroke(o->document(), i);
            QTest::qWait(5);
        }
        const QUuid fresh = a.create(QStringLiteral("B1"));
        QVERIFY(a.library.rename(ids[39], QStringLiteral("Renamed")));
        addStroke(s->document(), 1);
        a.library.setFolder(third, true);                         // changed their mind
        QTRY_VERIFY_WITH_TIMEOUT(!a.library.moving() && p.files(to).isEmpty(), 20000);
        QCOMPARE(QFileInfo(a.info(ids[3]).path).path(), p.boards());   // open, so it waits
        QCOMPARE(a.library.boards().size(), 41);
        s.reset();
        QTRY_VERIFY_WITH_TIMEOUT(p.files(p.boards()).isEmpty(), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(!a.library.moving(), 5000);
        QCOMPARE(progress.last(), (QVariantList{progress.last()[1], progress.last()[1]}));
        QCOMPARE(p.files(third).size(), 41);
        QVERIFY2(a.messages.isEmpty(), qPrintable(a.messages.join(u'|')));
        QCOMPARE(a.open(ids[3])->document().count(), 1);
        QCOMPARE(a.open(ids[5])->document().count(), 1);
        QVERIFY(a.open(fresh));
        QVERIFY(!QFileInfo::exists(p.paths.moveFile()));
        // Without moving: only another list.
        a.library.setFolder(to, false);
        QVERIFY(a.library.boards().isEmpty());
        a.library.setFolder(third, false);
        QCOMPARE(a.library.boards().size(), 41);
        a.library.setFolder(p.file(QStringLiteral("<not>/possible")), true);
        QCOMPARE(a.library.folder(), third);
        QCOMPARE(a.messages.size(), 1);
    }
    void withALog() {                                            // the app ended without closing the board
        Place p;
        const QString to = p.dir.filePath(QStringLiteral("To"));
        App a(p);
        const QUuid id = a.create(QStringLiteral("L"));
        {
            Helper h({QStringLiteral("hold"), p.dir.path(), id.toString()});
            QVERIFY(h.line("open").has_value());
            a.library.setFolder(to, true);                        // in use by the other process
            QTRY_COMPARE(a.messages.size(), 1);
            QCOMPARE(a.library.boards().size(), 1);
            h.kill(); h.waitForFinished();
        }
        QVERIFY(hasLog(p.file(QStringLiteral("L"))));
        App b(p);
        QCOMPARE(b.library.boards().size(), 1);
        QTRY_VERIFY(p.files(p.boards()).isEmpty());
        QTRY_VERIFY(!b.library.moving());
        QCOMPARE(b.open(id)->document().count(), 1);
    }
};
WB_TEST_MAIN(T)
#include "test_move.moc"
