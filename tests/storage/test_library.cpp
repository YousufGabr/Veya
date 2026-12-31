// The list of boards, removing, a second copy of the app, settings.
#include "StorageTest.h"
#include <QBuffer>
using namespace wb;
using namespace wbtest;
class T : public QObject {
    Q_OBJECT
private slots:
    void nothingIsTouchedBeforeUse() {
        Place p;
        { App a(p); }
        QCOMPARE(p.files(p.boards()).size(), 0);
        QVERIFY(!QFileInfo::exists(p.boards()));
        App b(p);
        QVERIFY(b.library.boards().isEmpty());
        QVERIFY(!QFileInfo::exists(p.boards()));
        QCOMPARE(b.library.open(newId()).problem, OpenProblem::Missing);
    }
    void copyMadeInExplorer() {
        Place p;
        App a(p);
        const QUuid id = a.create(QStringLiteral("Original"));
        { const auto s = a.open(id); addStroke(s->document(), 1); }
        QSignalSpy changed(&a.library, &IBoardLibrary::changed);
        QVERIFY(QFile::copy(p.file(QStringLiteral("Original")), p.file(QStringLiteral("Copy"))));
        QTRY_VERIFY_WITH_TIMEOUT(changed.count() > 0, 3000);            // the watcher
        const auto boards = a.library.boards();
        QCOMPARE(boards.size(), 2);
        QVERIFY(boards[0].id != boards[1].id);
        QCOMPARE(a.info(id).title, QStringLiteral("Original"));
        const QUuid other = boards[0].id == id ? boards[1].id : boards[0].id;
        QCOMPARE(a.info(other).title, QStringLiteral("Copy"));
        { const auto s = a.open(id), t = a.open(other); QVERIFY(s && t); QCOMPARE(t->boardId(), other); addStroke(t->document(), 9); }
        App b(p);
        QCOMPARE(b.library.boards().size(), 2);
        QCOMPARE(b.open(other)->document().count(), 2);
        QCOMPARE(b.open(id)->document().count(), 1);
    }
    void copyMadeWhileTheAppWasClosed() {
        Place p;
        QUuid id;
        { App a(p); id = a.create(QStringLiteral("M")); }
        QVERIFY(QFile::copy(p.file(QStringLiteral("M")), p.file(QStringLiteral("A copy"))));   // sorted before the original
        App a(p);
        QCOMPARE(a.library.boards().size(), 2);
        QCOMPARE(QFileInfo(a.info(id).path).completeBaseName(), QStringLiteral("M"));
    }
    void renamedAndRemovedOutside() {
        Place p;
        App a(p);
        const QUuid id = a.create(QStringLiteral("One")), two = a.create(QStringLiteral("Two"));
        QVERIFY(QFile::rename(p.file(QStringLiteral("One")), p.file(QStringLiteral("Other name"))));
        { const auto s = a.open(id); QVERIFY(s); }                      // found without waiting for the watcher
        QCOMPARE(a.info(id).title, QStringLiteral("One"));
        QVERIFY(QFile::remove(p.file(QStringLiteral("Two"))));
        QCOMPARE(a.library.open(two).problem, OpenProblem::Missing);
        QCOMPARE(a.library.boards().size(), 1);
    }
    void renaming() {
        Place p;
        App a(p);
        const QUuid id = a.create(QStringLiteral("Old")), taken = a.create(QStringLiteral("New"));
        QVERIFY(a.library.rename(id, QStringLiteral(" New ")));
        QCOMPARE(a.info(id).title, QStringLiteral("New"));
        QVERIFY(QFileInfo::exists(p.file(QStringLiteral("New (2)"))) && !QFileInfo::exists(p.file(QStringLiteral("Old"))));
        {
            const auto s = a.open(id);
            QSignalSpy spy(s.get(), &IBoardSession::titleChanged);
            QVERIFY(a.library.rename(id, QStringLiteral("While open")));
            QCOMPARE(spy.count(), 1);
            QCOMPARE(a.info(id).title, QStringLiteral("While open"));
            QCOMPARE(s->snapshot().title, QStringLiteral("While open"));
        }
        QCOMPARE(p.files(p.boards()), (QStringList{QStringLiteral("New.wboard"), QStringLiteral("While open.wboard")}));
        QVERIFY(a.library.rename(id, QStringLiteral("while OPEN")));    // only upper and lower case
        QCOMPARE(QFileInfo(a.info(id).path).completeBaseName(), QStringLiteral("while OPEN"));
        QVERIFY(p.files(p.boards()).contains(QStringLiteral("while OPEN.wboard")));
        QVERIFY(!a.library.rename(newId(), QStringLiteral("x")));
        App b(p);
        QCOMPARE(b.info(id).title, QStringLiteral("while OPEN"));
        QCOMPARE(b.info(taken).title, QStringLiteral("New"));
    }
    void removing() {
        Place p;
        App a(p);
        a.library.removeDelayMs = 300;
        const QUuid id = a.create(QStringLiteral("R")), kept = a.create(QStringLiteral("K")), last = a.create(QStringLiteral("L"));
        a.library.remove(id);
        QCOMPARE(a.library.boards().size(), 2);
        QCOMPARE(a.library.open(id).problem, OpenProblem::Missing);
        QVERIFY(QFileInfo::exists(p.file(QStringLiteral("R"))));
        a.library.remove(kept);
        a.library.undoRemove(kept);
        QTRY_VERIFY_WITH_TIMEOUT(!QFileInfo::exists(p.file(QStringLiteral("R"))), 3000);
        QTest::qWait(400);
        QCOMPARE(a.trashed.size(), 1);
        QVERIFY(a.info(kept).id == kept && a.info(id).id.isNull());
        // Open while removed: waits until it is closed.
        auto s = a.open(last);
        a.library.remove(last);
        QTest::qWait(500);
        QVERIFY(QFileInfo::exists(p.file(QStringLiteral("L"))));
        s.reset();
        QTRY_VERIFY_WITH_TIMEOUT(!QFileInfo::exists(p.file(QStringLiteral("L"))), 4000);
        a.library.trash = [](const QString&) { return false; };
        a.library.remove(kept);
        QTRY_COMPARE_WITH_TIMEOUT(a.messages.size(), 1, 3000);
        QCOMPARE(a.library.boards().size(), 1);                          // back in the list
    }
    void removingOnExit() {
        Place p;
        { App a(p); a.library.remove(a.create(QStringLiteral("R"))); a.library.shutdown(); QCOMPARE(a.trashed.size(), 1); }
        App a(p);
        QVERIFY(a.library.boards().isEmpty());
    }
    void realRecycleBin() {
        Place p;
        const QString f = p.dir.filePath(QStringLiteral("whiteboard test.txt"));
        QVERIFY(setBytes(f, "test"));
        QString there;
        QVERIFY(QFile::moveToTrash(f, &there));                          // what the app uses
        QVERIFY(!QFileInfo::exists(f));
        QVERIFY(!there.isEmpty());
        QFile::remove(there);                                            // leaves nothing in the user's bin
        const QFileInfo i(there);
        QFile::remove(i.path() + QStringLiteral("/$I") + i.fileName().mid(2));
    }
    void secondCopyOfTheApp() {
        Place p;
        App a(p);
        const QUuid id = a.create(QStringLiteral("Shared"));
        Helper h({QStringLiteral("hold"), p.dir.path(), id.toString()});
        QVERIFY(h.line("open").has_value());
        const auto r = a.library.open(id);
        QCOMPARE(r.problem, OpenProblem::InUse);
        QVERIFY(!r.session && r.error.contains(QStringLiteral("already open")));
        a.library.rescan();
        QCOMPARE(a.info(id).title, QStringLiteral("Shared"));            // stays in the list
        QVERIFY(!a.library.rename(id, QStringLiteral("x")));
        QCOMPARE(a.library.boards().size(), 1);
        h.write("\n");
        QVERIFY(h.waitForFinished(10000));
        const auto s = a.open(id);
        QVERIFY(s);
        QCOMPARE(s->document().count(), 1);
        // The other way round.
        Helper k({QStringLiteral("hold"), p.dir.path(), id.toString()});
        QVERIFY(k.waitForFinished(10000));
        QCOMPARE(k.exitCode(), 2);
    }
    void adding() {
        Place p;
        App a(p);
        AssetMap assets;
        auto b = oneOfEach(assets);
        const QUuid first = a.add(b, assets), second = a.add(b, assets);
        QCOMPARE(first, b.boardId);
        QVERIFY(second != first);
        b.boardId = {};
        b.pens.clear();
        QCOMPARE(a.open(a.add(b, assets))->pens(), a.settings.penPresets().first().pens);
        assets.insert(QByteArray(32, 'x'), {"wrong", QStringLiteral("image/png")});
        QVERIFY(!a.library.add(b, assets));
        QCOMPARE(a.library.boards().size(), 3);
    }
    void replacing() {
        Place p;
        App a(p);
        AssetMap assets;
        auto b = oneOfEach(assets);
        const QUuid id = a.add(b, assets);
        QCOMPARE(a.library.boards().size(), 1);
        const QString oldPath = a.info(id).path;

        // Open board cannot be replaced
        {
            const auto open = a.open(id);
            QVERIFY(open);
            QVERIFY(!a.library.replace(id, handwriting(2), {}));
        }

        // Replace preserves id, updates title, objects, and thumbnail
        BoardSnapshot replacement = handwriting(5);
        replacement.title = QStringLiteral("Replaced board");
        QImage img(16, 16, QImage::Format_ARGB32);
        img.fill(Qt::red);
        QByteArray png;
        QBuffer buf(&png);
        QVERIFY(buf.open(QIODevice::WriteOnly) && img.save(&buf, "PNG"));
        const auto res = a.library.replace(id, replacement, {}, png);
        QVERIFY2(res, qPrintable(res.error));
        QCOMPARE(*res.value, id);
        QCOMPARE(a.library.boards().size(), 1);
        QCOMPARE(a.info(id).title, QStringLiteral("Replaced board"));
        QVERIFY(!a.info(id).thumbnail.isEmpty());
        QVERIFY(!QFileInfo::exists(oldPath + QStringLiteral("-wal")));
        QVERIFY(!QFileInfo::exists(oldPath + QStringLiteral("-shm")));
        {
            const auto s = a.open(id);
            QVERIFY(s);
            QCOMPARE(s->document().count(), 5);
        }

        // Missing or removed id fails
        QVERIFY(!a.library.replace(newId(), replacement, {}));
        a.library.remove(id);
        QVERIFY(!a.library.replace(id, replacement, {}));
    }
    void openingFiles() {                                                // by a double-click in Explorer
        Place p, other;
        App a(p);
        const QUuid mine = a.add(handwriting(3));
        QCOMPARE(a.library.openFile(a.info(mine).path).value, std::optional(mine));
        QCOMPARE(a.library.boards().size(), 1);
        QVERIFY(!a.library.openFile(p.dir.filePath("missing.wboard")));
        const QString text = other.dir.filePath("text.wboard");
        QVERIFY(setBytes(text, "not a board"));
        QVERIFY(!a.library.openFile(text));
        QCOMPARE(p.files(p.boards()).size(), 1);
        // From elsewhere: a copy, the original stays as it is.
        QUuid far;
        QString file;
        { App b(other); far = b.add(handwriting(7)); file = b.info(far).path; }
        const QByteArray before = bytes(file);
        QCOMPARE(a.library.openFile(file).value, std::optional(far));
        QCOMPARE(a.open(far)->document().count(), 7);
        QCOMPARE(bytes(file), before);
        // The same file again opens the same board, with what has been drawn since.
        { const auto s = a.open(far); addStroke(s->document(), 5); }
        QCOMPARE(a.library.openFile(file).value, std::optional(far));
        QCOMPARE(a.open(far)->document().count(), 8);
        QCOMPARE(a.library.boards().size(), 2);
        // A newer state of it becomes a board of its own, so nothing is overwritten.
        QTest::qWait(20);
        { App b(other); const auto s = b.open(far); addStroke(s->document(), 1); addStroke(s->document(), 2); addStroke(s->document(), 3); }
        const auto third = a.library.openFile(file);
        QVERIFY(third && *third.value != far && *third.value != mine);
        QCOMPARE(a.open(*third.value)->document().count(), 10);
        QCOMPARE(a.open(far)->document().count(), 8);
    }
    void backupsPerDay() {
        Place p;
        App a(p);
        const QUuid id = a.add(handwriting(10));
        QVERIFY(!a.library.newestBackup(id));
        { a.open(id); }
        const QString dir = p.paths.backups() + u'/' + id.toString(QUuid::WithoutBraces);
        const QString today = QDate::currentDate().toString(Qt::ISODate) + QStringLiteral(".wboard");
        QCOMPARE(p.files(dir), QStringList{today});
        QVERIFY(a.library.newestBackup(id));
        for (int i = 1; i <= 3; ++i) QVERIFY(QFile::copy(dir + u'/' + today, dir + u'/' + QDate::currentDate().addDays(-i).toString(Qt::ISODate) + QStringLiteral(".wboard")));
        { const auto s = a.open(id); addStroke(s->document(), 1); }
        QCOMPARE(p.files(dir).size(), 4);                                // only the first opening of a day
        QVERIFY(QFile::remove(dir + u'/' + today));
        { a.open(id); }
        QCOMPARE(p.files(dir).size(), 3);
        QCOMPARE(p.files(dir).last(), today);
        // A damaged backup is passed over.
        QVERIFY(setBytes(dir + u'/' + today, bytes(dir + u'/' + today).left(3000)));
        QVERIFY(a.library.newestBackup(id));
        const auto r = a.library.restoreBackup(id);
        QVERIFY2(r, qPrintable(r.error));
        QCOMPARE(a.open(id)->document().count(), 10);
    }
    void settingsStay() {
        Place p;
        QUuid second, secondPens;
        {
            App a(p);
            auto& s = a.settings;
            s.setMouseTool(ToolId::Arrow); s.setPenButton2(PenAction::Undo); s.setTabletInput(TabletInput::WinTab);
            s.setEraseMode(EraseMode::Object); s.setThicknessPolicy(ThicknessPolicy::Never); s.setEraserSizePx(33.5f);
            s.setScribbleToErase(false); s.setScribbleSensitivity(ScribbleSensitivity::High); s.setExportPattern(true); s.setTheme(ThemeMode::Dark); s.setStartupAnimation(false);
            s.setRecentColors({0xff010203, 0xffaabbcc}); s.setRecentEmoji({QStringLiteral("1f600")});
            s.setTextFormat({{}, QStringLiteral("Arial"), 31, true, false, true, 0xff000000});
            s.setNoteFormat({{}, QStringLiteral("Georgia"), 12, false, true, false, 0xff000000});
            s.setWindowPlace(QStringLiteral("1 2 800 600"));
            auto v = s.backgroundPresets();
            second = newId();
            s.setBackgroundPresets(v << BackgroundPreset{second, QStringLiteral("Night"), {0xff101010, Pattern::Dots, 40, 0.5f}});
            s.setDefaultBackgroundPreset(second);
            auto w = s.penPresets();
            PenPreset n = w[0];
            n.id = secondPens = newId(); n.name = QStringLiteral("Fine");
            n.pens[1].texture = Texture::Ink; n.pens[1].thickness = 1.3f;
            s.setPenPresets(w << n);
            s.setDefaultPenPreset(secondPens);
            // The default preset cannot be deleted, and invalid lists are ignored.
            s.setBackgroundPresets({v[0]});
            QCOMPARE(s.backgroundPresets().size(), 2);
            s.setPenPresets({w[0]});
            QCOMPARE(s.penPresets().size(), 2);
            auto bad = s.penPresets(); bad[0].pens = QVector<PenProfile>(11, bad[0].pens[0]);
            s.setPenPresets(bad);
            QCOMPARE(s.penPresets()[0].pens.size(), 3);
            auto far = s.backgroundPresets(); far[0].style.spacing = 5000;
            s.setBackgroundPresets(far);
            QCOMPARE(s.backgroundPresets()[0].style.spacing, 32.f);
        }
        App a(p);
        auto& s = a.settings;
        QVERIFY(s.mouseTool() == ToolId::Arrow && s.penButton2() == PenAction::Undo && s.tabletInput() == TabletInput::WinTab);
        QVERIFY(s.eraseMode() == EraseMode::Object && s.thicknessPolicy() == ThicknessPolicy::Never && s.eraserSizePx() == 33.5f);
        QVERIFY(!s.scribbleToErase() && s.scribbleSensitivity() == ScribbleSensitivity::High && s.exportPattern() && s.theme() == ThemeMode::Dark && !s.startupAnimation());
        QCOMPARE(s.recentColors(), (QVector<QRgb>{0xff010203, 0xffaabbcc}));
        QCOMPARE(s.recentEmoji(), QStringList{QStringLiteral("1f600")});
        QCOMPARE(s.defaultBackgroundPreset(), second);
        QCOMPARE(s.defaultPenPreset(), secondPens);
        QCOMPARE(s.textFormat(), (TextRun{{}, QStringLiteral("Arial"), 31, true, false, true, 0xff000000}));
        QCOMPARE(s.noteFormat(), (TextRun{{}, QStringLiteral("Georgia"), 12, false, true, false, 0xff000000}));
        QCOMPARE(s.windowPlace(), QStringLiteral("1 2 800 600"));
        const BackgroundPreset b = s.backgroundPresets()[1];
        QVERIFY(b.name == u"Night" && b.style == (BoardStyle{0xff101010, Pattern::Dots, 40, 0.5f}));
        const PenPreset n = s.penPresets()[1];
        QVERIFY(n.name == u"Fine" && n.pens[1].texture == Texture::Ink && n.pens[1].thickness == 1.3f);
    }
    // A preset used to hold a background and pens together.
    void oldPresetsAreSeparated() {
        Place p;
        QVERIFY(QDir().mkpath(p.paths.data));
        const QByteArray old = QByteArray("{'presets':["
            "{'id':'11111111-1111-4111-8111-111111111111','name':'Default','background':'#ffffff','pattern':'none','spacing':32,"
             "'pens':[{'id':'aaaaaaaa-1111-4111-8111-111111111111','name':'Pen','texture':'pen','thickness':3,'color':'#1f1f1f'}]},"
            "{'id':'22222222-2222-4222-8222-222222222222','name':'Maths','background':'#14213d','pattern':'grid','spacing':48,"
             "'pens':[{'id':'bbbbbbbb-1111-4111-8111-111111111111','name':'Chalk','texture':'pencil','thickness':6,'color':'#ffffff'},"
                     "{'id':'cccccccc-1111-4111-8111-111111111111','name':'Mark','texture':'highlighter','thickness':20,'color':'#ffe600'}]}],"
            "'defaultPreset':'22222222-2222-4222-8222-222222222222'}").replace('\'', '"');
        QVERIFY(setBytes(p.paths.settingsFile, old));
        const QUuid first(QStringLiteral("11111111-1111-4111-8111-111111111111")), maths(QStringLiteral("22222222-2222-4222-8222-222222222222"));
        const auto check = [&](Settings& s) {
            QCOMPARE(s.backgroundPresets().size(), 2);
            QCOMPARE(s.backgroundPresets()[0].id, first);
            QCOMPARE(s.backgroundPresets()[1].name, QStringLiteral("Maths"));
            QCOMPARE(s.backgroundPresets()[1].style, (BoardStyle{0xff14213d, Pattern::Grid, 48}));
            QCOMPARE(s.defaultBackgroundPreset(), maths);
            QCOMPARE(s.penPresets().size(), 2);
            QCOMPARE(s.penPresets()[1].name, QStringLiteral("Maths"));
            QCOMPARE(s.penPresets()[1].pens.size(), 2);
            QCOMPARE(s.penPresets()[1].pens[0].name, QStringLiteral("Chalk"));
            QCOMPARE(s.penPresets()[1].pens[0].texture, Texture::Pencil);
        };
        {
            App a(p);
            check(a.settings);
            QCOMPARE(a.settings.defaultPenPreset(), maths);
            a.settings.setDefaultPenPreset(first);           // from now on on its own
        }
        {
            App a(p);
            check(a.settings);                               // read from the new entries, not once more from the old ones
            QCOMPARE(a.settings.defaultPenPreset(), first);
            a.settings.setPenPresets({a.settings.penPresets()[0]});
        }
        App a(p);
        QCOMPARE(a.settings.penPresets().size(), 1);         // deleted ones do not come back
        QCOMPARE(a.settings.backgroundPresets().size(), 2);
        QVERIFY(bytes(p.paths.settingsFile).contains("\"defaultPreset\""));   // an older version still finds its own
    }
    void settingsDamaged_data() {
        QTest::addColumn<QByteArray>("text");
        QTest::addColumn<bool>("renamed");
        QTest::newRow("cut off") << QByteArray("{\"mouseTool\": \"dr") << true;
        QTest::newRow("empty") << QByteArray("") << true;
        QTest::newRow("noise") << QByteArray(500, '\x81') << true;
        QTest::newRow("list") << QByteArray("[1]") << true;
        QTest::newRow("wrong values") << QByteArray("{'mouseTool':7,'eraserSizePx':'x','penButton1':'fly','recentColors':[1,'#zz','#112233'],"
            "'presets':[{'id':'x','pens':[]},{'pens':[{'thickness':-4}]},5],'defaultPreset':4,'future':{'a':1}}").replace('\'', '"') << false;
    }
    void settingsDamaged() {
        QFETCH(QByteArray, text);
        QFETCH(bool, renamed);
        Place p;
        QVERIFY(QDir().mkpath(p.paths.data));
        QVERIFY(setBytes(p.paths.settingsFile, text));
        {
            App a(p);
            QCOMPARE(a.settings.mouseTool(), ToolId::Select);
            QCOMPARE(a.settings.eraserSizePx(), 24.f);
            QCOMPARE(a.settings.backgroundPresets().size(), 1);
            QCOMPARE(a.settings.defaultBackgroundPreset(), a.settings.backgroundPresets()[0].id);
            QCOMPARE(a.settings.penPresets().size(), 1);
            QCOMPARE(a.settings.penPresets()[0].pens.size(), 3);
            QCOMPARE(a.settings.defaultPenPreset(), a.settings.penPresets()[0].id);
            a.settings.setMouseTool(ToolId::Pan);
        }
        const auto kept = p.files(p.paths.data).filter(QStringLiteral("damaged"));
        QCOMPARE(kept.size(), renamed ? 1 : 0);
        if (renamed) QCOMPARE(bytes(p.paths.data + u'/' + kept[0]), text);
        else QVERIFY(bytes(p.paths.settingsFile).contains("future"));
        QCOMPARE(App(p).settings.mouseTool(), ToolId::Pan);
    }
};
WB_TEST_MAIN(T)
#include "test_library.moc"
