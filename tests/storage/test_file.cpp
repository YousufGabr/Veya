// The file itself: tables, versions, foreign and write-protected files, names.
#include "StorageTest.h"
using namespace wb;
using namespace wbtest;
class T : public QObject {
    Q_OBJECT
    static bool sql(const QString& path, const QStringList& statements) {
        Db db;
        if (!db.open(path, Db::ReadWrite)) return false;
        for (const auto& s : statements) if (!db.exec(s)) { qWarning("%s", qPrintable(db.error())); return false; }
        return true;
    }
    static QVariant ask(const QString& path, const QString& q) { Db db; return db.open(path, Db::ReadOnly) ? db.value(q) : QVariant(); }
private slots:
    void format() {
        Place p;
        App a(p);
        AssetMap assets;
        const auto board = oneOfEach(assets);
        const QUuid id = a.add(board, assets);
        QCOMPARE(id, board.boardId);
        const QString f = p.file(QStringLiteral("One of each"));
        { const auto s = a.open(id); addStroke(s->document(), 3); QVERIFY(QFileInfo::exists(f + QStringLiteral("-wal"))); QVERIFY(!QFileInfo::exists(f + QStringLiteral("-shm"))); }
        QCOMPARE(p.files(p.boards()), QStringList{QStringLiteral("One of each.wboard")});    // one clean file
        QCOMPARE(ask(f, QStringLiteral("PRAGMA application_id")).toInt(), 0x57424F44);
        QCOMPARE(ask(f, QStringLiteral("PRAGMA user_version")).toInt(), 1);
        QCOMPARE(ask(f, QStringLiteral("SELECT count(*) FROM objects")).toInt(), int(board.objects.size()) + 1);
        QCOMPARE(ask(f, QStringLiteral("SELECT count(*) FROM assets")).toInt(), int(assets.size()));
        QCOMPARE(ask(f, QStringLiteral("SELECT value FROM meta WHERE key='board_id'")).toString(), id.toString(QUuid::WithoutBraces));
        QCOMPARE(ask(f, QStringLiteral("SELECT group_concat(key, ' ') FROM (SELECT key FROM meta ORDER BY key)")).toString(),
                 QStringLiteral("board_id created modified pens style title view"));
        QCOMPARE(ask(f, QStringLiteral("SELECT count(*) FROM objects WHERE x0 IS NULL OR x1 < x0 OR y1 < y0")).toInt(), 0);
    }
    void olderVersionIsBackedUpAndUpgraded() {
        Place p;
        App a(p);
        const QUuid id = a.create(QStringLiteral("Old"));
        const QString f = p.file(QStringLiteral("Old"));
        QVERIFY(sql(f, {QStringLiteral("DROP TABLE thumb"), QStringLiteral("PRAGMA user_version=0")}));
        { const auto s = a.open(id); QVERIFY(s); s->setThumbnail(QImage(10, 10, QImage::Format_RGB32)); QVERIFY(s->flush(5000)); }
        QCOMPARE(ask(f, QStringLiteral("PRAGMA user_version")).toInt(), 1);
        const QString backups = p.paths.backups() + u'/' + id.toString(QUuid::WithoutBraces);
        const auto kept = p.files(backups).filter(QStringLiteral("-v0"));
        QCOMPARE(kept.size(), 1);
        QCOMPARE(ask(backups + u'/' + kept.first(), QStringLiteral("PRAGMA user_version")).toInt(), 0);
    }
    void newerVersionIsReadOnly() {
        Place p;
        App a(p);
        AssetMap assets;
        const QUuid id = a.add(oneOfEach(assets), assets);
        const QString f = p.file(QStringLiteral("One of each"));
        QVERIFY(sql(f, {QStringLiteral("PRAGMA user_version=2"), QStringLiteral("CREATE TABLE more (x)")}));
        const QByteArray before = bytes(f);
        a.library.rescan();
        QVERIFY(a.info(id).readOnly);
        {
            const auto r = a.library.open(id);
            QVERIFY(r.session && r.session->readOnly());
            QVERIFY(r.error.contains(QStringLiteral("newer")));
            QCOMPARE(r.session->document().count(), 16);
            QCOMPARE(r.session->assets().get(assets.cbegin().key()), assets.cbegin()->first);
            r.session->setViewport({{1, 1}, 2});
            QCOMPARE(r.session->saveState(), SaveState::Saved);
            addStroke(r.session->document(), 1);                           // should not happen, but is not hidden
            QCOMPARE(r.session->saveState(), SaveState::Failing);
            QVERIFY(!r.session->flush(1000));
            QVERIFY(r.session->saveCopyTo(p.dir.filePath(QStringLiteral("copy.wboard"))));
            QCOMPARE(ask(p.dir.filePath(QStringLiteral("copy.wboard")), QStringLiteral("SELECT count(*) FROM objects")).toInt(), 17);
        }
        QVERIFY(!a.library.rename(id, QStringLiteral("x")));
        QCOMPARE(bytes(f), before);
    }
    void newerVersionWithALogShowsEverything() {
        Place p;
        QUuid id;
        const QString f = p.file(QStringLiteral("Log"));
        {
            App a(p);
            id = a.create(QStringLiteral("Log"));
            Helper h({QStringLiteral("hold"), p.dir.path(), id.toString()});
            QVERIFY(h.line("open").has_value());
            h.kill(); h.waitForFinished();
        }
        QVERIFY(hasLog(f));
        // The version is changed inside a copy of the log, as a newer app would leave it.
        { Db db; QVERIFY(db.open(f, Db::ReadWrite)); QVERIFY(db.exec(QStringLiteral("PRAGMA locking_mode=EXCLUSIVE"))); QVERIFY(db.exec(QStringLiteral("PRAGMA user_version=9")));
          QVERIFY(QFile::copy(f, f + QStringLiteral("2"))); QVERIFY(QFile::copy(f + QStringLiteral("-wal"), f + QStringLiteral("2-wal"))); }
        QFile::remove(f);
        QVERIFY(QFile::rename(f + QStringLiteral("2"), f) && QFile::rename(f + QStringLiteral("2-wal"), f + QStringLiteral("-wal")));
        const QByteArray before = bytes(f), log = bytes(f + QStringLiteral("-wal"));
        App a(p);
        {
            const auto s = a.open(id);
            QVERIFY(s && s->readOnly());
            QCOMPARE(s->document().count(), 1);
        }
        QVERIFY(bytes(f) == before && bytes(f + QStringLiteral("-wal")) == log);
        QCOMPARE(a.open(id)->document().count(), 1);
    }
    void writeProtected() {
        Place p;
        App a(p);
        const QUuid id = a.create(QStringLiteral("Protected"));
        const QString f = p.file(QStringLiteral("Protected"));
        QVERIFY(QFile::setPermissions(f, QFile::ReadOwner | QFile::ReadUser));
        a.library.rescan();
        QVERIFY(a.info(id).readOnly);
        { const auto s = a.open(id); QVERIFY(s && s->readOnly()); }
        QVERIFY(QFile::setPermissions(f, QFile::ReadOwner | QFile::WriteOwner));
        { const auto s = a.open(id); QVERIFY(s && !s->readOnly()); }
    }
    void foreignFiles() {
        Place p;
        App a(p);
        const QUuid id = a.create(QStringLiteral("Trigger"));
        QVERIFY(sql(p.file(QStringLiteral("Trigger")), {QStringLiteral("CREATE TRIGGER t AFTER INSERT ON objects BEGIN DELETE FROM objects; END")}));
        QCOMPARE(a.library.open(id).problem, OpenProblem::Damaged);
        QVERIFY(setBytes(p.file(QStringLiteral("Empty")), {}));
        QVERIFY(setBytes(p.file(QStringLiteral("Text")), "This is not a board, but it is long enough to look at." + QByteArray(5000, ' ')));
        { Db db; QVERIFY(db.open(p.file(QStringLiteral("Other")), Db::Create)); QVERIFY(db.exec(QStringLiteral("CREATE TABLE x (y)"))); }
        a.library.rescan();
        QCOMPARE(a.library.boards().size(), 4);
        for (const auto& b : a.library.boards()) QCOMPARE(a.library.open(b.id).problem, OpenProblem::Damaged);
        QCOMPARE(a.library.boards().size(), 4);
    }
    void names_data() {
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("file");
        QTest::newRow("plain") << "Plan 1" << "Plan 1";
        QTest::newRow("forbidden") << "a/b\\c:d*e?f\"g<h>i|j" << "a b c d e f g h i j";
        QTest::newRow("dots") << "..end... " << "..end";
        QTest::newRow("reserved") << "con" << "_con";
        QTest::newRow("reserved with ending") << "LPT1.notes" << "_LPT1.notes";
        QTest::newRow("only signs") << "???" << "Board";
        QTest::newRow("arabic") << QString::fromUtf8("\u0645\u0631\u062d\u0628\u0627") << QString::fromUtf8("\u0645\u0631\u062d\u0628\u0627");
        QTest::newRow("percent") << "100% #1 & more" << "100% #1 & more";
        QTest::newRow("long") << QString(150, 'x') << QString(100, 'x');
        QTest::newRow("emoji at the end") << QString(99, 'x') + QString::fromUtf8("\U0001F600") << QString(99, 'x');
    }
    void names() {
        QFETCH(QString, title);
        QFETCH(QString, file);
        Place p;
        App a(p);
        const QUuid id = a.create(title), second = a.create(title);
        QVERIFY2(QFileInfo::exists(p.file(file)), qPrintable(p.files(p.boards()).join(u'|')));
        QVERIFY(QFileInfo::exists(p.file(file + QStringLiteral(" (2)"))));
        QCOMPARE(a.info(id).title, cleanTitle(title));
        { const auto s = a.open(second); QVERIFY(s); addStroke(s->document(), 1); }
        App b(p);
        QCOMPARE(b.info(second).title, cleanTitle(title));
        QCOMPARE(b.open(second)->document().count(), 1);
    }
};
WB_TEST_MAIN(T)
#include "test_file.moc"
