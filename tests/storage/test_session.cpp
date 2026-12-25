// Autosave, pictures, and what happens when the drive does not cooperate.
#include "StorageTest.h"
#include <thread>
using namespace wb;
using namespace wbtest;
class T : public QObject {
    Q_OBJECT
    static qint64 count(const QString& path, const QString& table) {
        TempCopy c;
        Db db;
        if (!c.make(path, QDir::tempPath() + QStringLiteral("/wbtest"))) { if (!db.open(path, Db::Immutable)) return -1; }
        else if (!db.open(c.path, Db::ReadWrite)) return -1;
        return db.value(QStringLiteral("SELECT count(*) FROM ") + table).toLongLong();
    }
private slots:
    void savesByItself() {
        Place p;
        App a(p);
        const auto s = a.open(a.create(QStringLiteral("B")));
        QSignalSpy spy(s.get(), &IBoardSession::saveStateChanged);
        QCOMPARE(s->saveState(), SaveState::Saved);
        addStroke(s->document(), 0);
        QCOMPARE(s->saveState(), SaveState::Saving);
        QTRY_COMPARE_WITH_TIMEOUT(s->saveState(), SaveState::Saved, 1000);
        QCOMPARE(spy.count(), 2);
        QCOMPARE(count(p.file(QStringLiteral("B")), QStringLiteral("objects")), 1);
        s->document().undo();
        QTRY_COMPARE_WITH_TIMEOUT(s->saveState(), SaveState::Saved, 1000);
        QVERIFY(s->flush(1000));
        QCOMPARE(count(p.file(QStringLiteral("B")), QStringLiteral("objects")), 0);
        s->setViewport({{4, 5}, 3});                       // moving the view is no reason for "saving"
        QCOMPARE(s->saveState(), SaveState::Saved);
    }
    void everythingReturns() {
        Place p;
        QUuid id;
        QVector<QByteArray> expected;
        BoardSnapshot before;
        QRandomGenerator r(5);
        {
            App a(p);
            AssetMap assets;
            id = a.create(QStringLiteral("Random"));
            const auto s = a.open(id);
            Document& d = s->document();
            for (int i = 0; i < 300; ++i) {
                const int what = r.bounded(10);
                if (what < 5 || !d.count()) { AssetMap m; const auto o = randomObject(r, &m); for (const auto& x : m) s->assets().put(x.first, x.second); d.apply({{}, {{nullptr, o}}, {}, {}}); }
                else if (what < 6) d.apply({{}, {{d.inOrder()[r.bounded(d.count())], nullptr}}, {}, {}});
                else if (what < 7) d.apply({{}, {{nullptr, moved(d.inOrder()[r.bounded(d.count())], {3, 4})}}, {}, {}});
                else if (what < 8) d.undo();
                else if (what < 9) d.redo();
                else d.apply({{}, {}, std::pair{d.style(), BoardStyle{0xff000000 | r.bounded(0xffffff), Pattern::Grid, 25}}, {}});
                if (i % 40 == 0) QTest::qWait(60);
            }
            s->setViewport({{11, 12}, 0.5});
            s->setThumbnail(QImage(1600, 900, QImage::Format_RGB32));
            expected = content(d);
            before = s->snapshot();
        }
        App a(p);
        QCOMPARE(QImage::fromData(a.info(id).thumbnail).width(), 800);
        QCOMPARE(a.info(id).modified, before.modified);
        const auto s = a.open(id);
        QCOMPARE(content(s->document()), expected);
        const auto now = s->snapshot();
        QCOMPARE(now.style, before.style);
        QCOMPARE(now.pens, before.pens);
        QCOMPARE(now.view.center, before.view.center);
        QCOMPARE(now.created, before.created);
        QCOMPARE(now.modified, before.modified);
        for (const auto& h : usedAssets(s->document().inOrder())) QVERIFY(!s->assets().get(h).isEmpty());
    }
    void unusedAssetsGoWhenClosing() {
        Place p;
        App a(p);
        const QUuid id = a.create(QStringLiteral("A"));
        const QString f = p.file(QStringLiteral("A"));
        AssetHash kept, gone;
        {
            const auto s = a.open(id);
            AssetMap m;
            const auto one = image({0, 0}, m, {300, 300}, 0xff112233);
            kept = s->assets().put(m.cbegin()->first, m.cbegin()->second);
            gone = s->assets().put(QByteArray(3'000'000, 'x'), QStringLiteral("image/png"));
            Object o;
            o.data = ImageData{gone, {50, 50}, {50, 50}};
            const auto two = makeObject(o);
            s->document().apply({{}, {{nullptr, one}, {nullptr, two}}, {}, {}});
            s->document().apply({{}, {{two, nullptr}}, {}, {}});
            QVERIFY(s->flush(5000));
            QCOMPARE(count(f, QStringLiteral("assets")), 2);        // undo may still need it
            QCOMPARE(s->assets().get(gone).size(), 3'000'000);
        }
        QCOMPARE(count(f, QStringLiteral("assets")), 1);
        QVERIFY2(QFileInfo(f).size() < 1'000'000, "the space is given back");
        const auto s = a.open(id);
        QVERIFY(!s->assets().get(kept).isEmpty() && s->assets().get(gone).isEmpty());
    }
    void assetsFromManyThreads() {
        Place p;
        App a(p);
        const auto s = a.open(a.create(QStringLiteral("T")));
        QVector<AssetHash> hashes;
        for (int i = 0; i < 40; ++i) hashes << s->assets().put(QByteArray(4 << 20, char(i)), QStringLiteral("t/%1").arg(i));   // 160 MB, more than the cache
        std::atomic<int> wrong{0};
        std::vector<std::thread> threads;
        for (int t = 0; t < 6; ++t)
            threads.emplace_back([&, t] {
                for (int k = 0; k < 40; ++k) {
                    const int i = (k * 7 + t * 5) % 40;
                    const auto d = s->assets().get(hashes[i]);
                    if (d.size() != 4 << 20 || d[0] != char(i) || s->assets().mime(hashes[i]) != QStringLiteral("t/%1").arg(i)) ++wrong;
                    s->assets().put(QByteArray(1000, char(t * 40 + k)), QStringLiteral("x"));
                }
            });
        for (int i = 0; i < 30; ++i) addStroke(s->document(), i);
        for (auto& t : threads) t.join();
        QCOMPARE(wrong.load(), 0);
        QVERIFY(s->flush(20000));
    }
    void fullDisk() {
        Place p;
        QVector<QByteArray> expected;
        QUuid id;
        const QByteArray big(2'000'000, 'b');
        {
            App a(p);
            id = a.add(handwriting(50));
            const auto s = a.open(id);
            s->store().testLimitSize(true);              // SQLite itself reports a full disk
            for (int i = 0; i < 60; ++i) addStroke(s->document(), i);
            const auto h = s->assets().put(big, QStringLiteral("a/b"));
            Object o; o.data = ImageData{h, {50, 50}, {50, 50}};
            s->document().apply({{}, {{nullptr, makeObject(o)}}, {}, {}});
            QTRY_COMPARE_WITH_TIMEOUT(s->saveState(), SaveState::Failing, 2000);
            QVERIFY(s->saveError().contains(QStringLiteral("space")));
            QVERIFY(!s->flush(3000));
            QCOMPARE(s->assets().get(h), big);
            QTest::qWait(1500);                          // more attempts, more work
            s->document().undo();
            s->document().redo();
            for (int i = 0; i < 20; ++i) addStroke(s->document(), 100 + i);
            QCOMPARE(s->saveState(), SaveState::Failing);
            QVERIFY(s->saveCopyTo(p.dir.filePath(QStringLiteral("elsewhere.wboard"))));
            s->store().testLimitSize(false);
            QTRY_COMPARE_WITH_TIMEOUT(s->saveState(), SaveState::Saved, 9000);   // by itself
            QVERIFY(s->saveError().isEmpty());
            expected = content(s->document());
        }
        App a(p);
        const auto s = a.open(id);
        QCOMPARE(s->document().count(), 131);
        QCOMPARE(content(s->document()), expected);
        QCOMPARE(s->assets().get(QCryptographicHash::hash(big, QCryptographicHash::Sha256)), big);
        // The copy is a complete board.
        QVERIFY(isIntact(p.dir.filePath(QStringLiteral("elsewhere.wboard"))));
        QCOMPARE(count(p.dir.filePath(QStringLiteral("elsewhere.wboard")), QStringLiteral("objects")), 131);
        QCOMPARE(count(p.dir.filePath(QStringLiteral("elsewhere.wboard")), QStringLiteral("assets")), 1);
    }
    void driveRemovedAndBack() {
        Place p;
        App a(p);
        const QUuid id = a.create(QStringLiteral("D"));
        const QString f = p.file(QStringLiteral("D")), away = p.dir.filePath(QStringLiteral("away"));
        {
            const auto s = a.open(id);
            addStroke(s->document(), 0);
            QVERIFY(s->flush(5000));
            s->store().testDisconnect();
            QVERIFY(QFile::rename(f, away));
            if (QFile::exists(f + QStringLiteral("-wal"))) QVERIFY(QFile::rename(f + QStringLiteral("-wal"), away + QStringLiteral("-wal")));
            addStroke(s->document(), 1);
            QTRY_COMPARE_WITH_TIMEOUT(s->saveState(), SaveState::Failing, 2000);
            QVERIFY2(!QFile::exists(f), "no new file in the wrong place");
            // Another drive with a different board of the same name.
            { Place q; App b(q); b.create(QStringLiteral("D")); QVERIFY(QFile::copy(q.file(QStringLiteral("D")), f)); }
            const QByteArray other = bytes(f);
            QVERIFY(!s->flush(3000));
            QCOMPARE(bytes(f), other);
            QVERIFY(QFile::remove(f));
            QVERIFY(QFile::rename(away, f));
            if (QFile::exists(away + QStringLiteral("-wal"))) QVERIFY(QFile::rename(away + QStringLiteral("-wal"), f + QStringLiteral("-wal")));
            QTRY_COMPARE_WITH_TIMEOUT(s->saveState(), SaveState::Saved, 9000);
        }
        QCOMPARE(a.open(id)->document().count(), 2);
    }
    void closingWhileItFailsRescuesTheBoard() {
        Place p;
        QUuid id;
        AssetMap assets;
        const auto board = oneOfEach(assets);
        {
            App a(p);
            id = a.add(board, assets);
            auto s = a.open(id);
            s->store().testLimitSize(true);
            for (int i = 0; i < 100; ++i) addStroke(s->document(), i);
            s.reset();
            QCOMPARE(a.messages.size(), 1);
            QCOMPARE(a.library.boards().size(), 2);
            QVERIFY(QFileInfo::exists(p.paths.rescued() + QStringLiteral("/One of each (rescued).wboard")));
        }
        App a(p);                                         // next start: moved into the folder
        QCOMPARE(a.library.boards().size(), 2);
        QTRY_VERIFY(QFileInfo::exists(p.file(QStringLiteral("One of each (rescued)"))));
        QVERIFY(p.files(p.paths.rescued()).isEmpty());
        for (const auto& b : a.library.boards()) {
            const auto s = a.open(b.id);
            QCOMPARE(s->document().count(), int(board.objects.size()) + (b.id == id ? 0 : 100));
            for (auto it = assets.cbegin(); it != assets.cend(); ++it) QCOMPARE(s->assets().get(it.key()), it->first);
        }
    }
    void copies() {
        Place p;
        App a(p);
        AssetMap assets;
        const auto s = a.open(a.add(oneOfEach(assets), assets));
        addStroke(s->document(), 3);
        const QString c = p.dir.filePath(QStringLiteral("copy.wboard"));
        QVERIFY(s->saveCopyTo(c) && s->saveCopyTo(c));    // also over an older copy
        QVERIFY(isIntact(c));
        QCOMPARE(count(c, QStringLiteral("objects")), s->document().count());
        QVERIFY(!s->saveCopyTo(s->path()));
        QVERIFY(!s->saveCopyTo(p.dir.filePath(QStringLiteral("no/such/folder/x.wboard"))));
        QCOMPARE(p.files(p.dir.path()), QStringList{QStringLiteral("copy.wboard")});
    }
    void unreadableObjectsStayInTheFile() {
        Place p;
        App a(p);
        const QUuid id = a.add(handwriting(20));
        const QString f = p.file(QStringLiteral("Handwriting"));
        { Db db; QVERIFY(db.open(f, Db::ReadWrite)); QVERIFY(db.exec(QStringLiteral("UPDATE objects SET payload = x'00' WHERE id IN (SELECT id FROM objects LIMIT 2)"))); }
        {
            const auto r = a.library.open(id);
            QVERIFY(r.session);
            QVERIFY(r.error.contains(u'2'));
            QCOMPARE(r.session->document().count(), 18);
            addStroke(r.session->document(), 0);
        }
        QCOMPARE(count(f, QStringLiteral("objects")), 21);
    }
};
WB_TEST_MAIN(T)
#include "test_session.moc"
