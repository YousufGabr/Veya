// The emoji picker and the PDF dialog, in a window over the canvas.
#include "ContentBackend.h"
#include "Samples.h"
#include "TestBoard.h"
#include <windows.h>
using namespace wb;
using namespace wb::content;
namespace {
QStringList warnings;
void collect(QtMsgType t, const QMessageLogContext&, const QString& m) {
    if (t == QtWarningMsg || t == QtCriticalMsg) warnings << m;
    fprintf(stderr, "%s\n", qPrintable(m));
}
}  // namespace
class T : public QObject {
    Q_OBJECT
    static QObject* load(wbtest::TestBoard& b, const char* url) {
        QQmlComponent c(b.view.engine(), QUrl(QString::fromLatin1(url)));
        QObject* o = c.isReady() ? c.beginCreate(b.view.engine()->rootContext()) : nullptr;
        if (!o) qFatal("%s", qPrintable(c.errorString()));
        o->setParent(b.view.rootObject());
        if (auto* i = qobject_cast<QQuickItem*>(o)) { i->setParentItem(b.view.rootObject()); i->setPosition({20, 180}); }
        else o->setProperty("parent", QVariant::fromValue(b.view.contentItem()));
        c.completeCreate();
        return o;
    }
    static QQuickItem* find(QObject* root, const char* name) {
        auto* i = root->findChild<QQuickItem*>(QString::fromLatin1(name));
        if (!i) qFatal("no %s", name);
        return i;
    }
    static void click(wbtest::TestBoard& b, QQuickItem* i, QPointF at = {-1, -1}) {
        const QPointF p = i->mapToScene(at.x() < 0 ? QPointF(i->width() / 2, i->height() / 2) : at);
        b.mouseWindow(QEvent::MouseMove, p, Qt::NoButton);
        b.mouseWindow(QEvent::MouseButtonPress, p);
        b.mouseWindow(QEvent::MouseButtonRelease, p);
        QTest::qWait(30);
    }
private slots:
    void initTestCase() { qInstallMessageHandler(collect); }
    void opensFast() {
        // Processor time, because other programs may hold this one up. "first" includes loading Qt's controls.
        wbtest::TestBoard b;
        b.settled();
        ULONG64 from, to;
        QElapsedTimer t;
        t.start();
        QueryThreadCycleTime(GetCurrentThread(), &from);
        while (t.elapsed() < 30) {}
        QueryThreadCycleTime(GetCurrentThread(), &to);
        const double perMs = double(to - from) / 30;
        for (const char* what : {"first", "second"}) {
            QSignalSpy frame(&b.view, &QQuickWindow::frameSwapped);
            t.start();
            QueryThreadCycleTime(GetCurrentThread(), &from);
            auto* p = load(b, "qrc:/wb/content/EmojiPicker.qml");
            QVERIFY(frame.wait());
            QueryThreadCycleTime(GetCurrentThread(), &to);
            qInfo("%s opening: %.0f ms of work, on screen after %lld ms", what, (to - from) / perMs, t.elapsed());
            QVERIFY((to - from) / perMs < 100);
            delete p;
        }
    }
    void pickerWorks() {
        wbtest::TestBoard b;
        b.modules.services.router->setTool(Device::Mouse, ToolId::Emoji, {{"code", "1f600"}});
        auto* p = qobject_cast<QQuickItem*>(load(b, "qrc:/wb/content/EmojiPicker.qml"));
        auto* grid = find(p, "grid");
        auto* field = find(p, "search");
        QSignalSpy picked(p, SIGNAL(picked(QString)));
        b.settled().save("picker-smileys.png");
        QCOMPARE(grid->property("count").toInt(), 169);
        // Only visible rows have pictures
        int cells = 0;
        const auto content = grid->property("contentItem").value<QQuickItem*>();
        for (auto* c : content->childItems()) cells += c->property("code").isValid();
        qInfo("%d cells exist", cells);
        QVERIFY(cells > 40 && cells < 100);
        click(b, grid, {60, 20});
        QCOMPARE(picked.count(), 1);
        QCOMPARE(picked[0][0].toString(), QStringLiteral("1f603"));
        QCOMPARE(b.services.settings->recentEmoji(), QStringList("1f603"));
        QCOMPARE(b.doc().count(), 0);                                        // the canvas did not get the click
        field->setProperty("text", "heart");
        QTest::qWait(700);
        b.settled().save("picker-search.png");
        QVERIFY(grid->property("count").toInt() > 20);
        field->setProperty("text", "qqqq");
        b.settled().save("picker-nothing.png");
        QCOMPARE(grid->property("count").toInt(), 0);
        auto* tabs = find(p, "tabs");
        click(b, tabs, {tabs->width() * 0.05, 18});                         // last used
        QCOMPARE(grid->property("count").toInt(), 1);
        click(b, tabs, {tabs->width() * 0.95, 18});                         // flags
        QCOMPARE(grid->property("count").toInt(), 8);
        b.settled().save("picker-flags.png");
        // Drag onto the board
        const QPointF from = grid->mapToScene({20, 20}), to = b.at({200, -100});
        b.mouseWindow(QEvent::MouseMove, from, Qt::NoButton);
        b.mouseWindow(QEvent::MouseButtonPress, from);
        for (int i = 1; i <= 10; ++i) b.mouseWindow(QEvent::MouseMove, from + (to - from) * i / 10);
        b.settled().save("picker-drag.png");
        QCOMPARE(b.doc().count(), 0);
        b.mouseWindow(QEvent::MouseButtonRelease, to);
        QCOMPARE(b.doc().count(), 1);
        const auto o = b.doc().inOrder()[0];
        QVERIFY((o->origin - QPointF(200, -100)).manhattanLength() < 1);
        QCOMPARE(o->as<EmojiData>()->code, QStringLiteral("1f3c1"));
        QCOMPARE(picked.count(), 1);
        // Back inside the picker: nothing happens
        b.mouseWindow(QEvent::MouseButtonPress, from);
        b.mouseWindow(QEvent::MouseMove, from + QPointF(30, 30));
        b.mouseWindow(QEvent::MouseButtonRelease, from + QPointF(30, 30));
        QCOMPARE(b.doc().count(), 1);
        QCOMPARE(picked.count(), 1);
        // And a click on the board places one with the tool
        b.drag(QList<QPointF>{QPointF(250, 200)});
        QCOMPARE(b.doc().count(), 2);
    }
    void pdfDialog() {
        wbtest::TestBoard b;
        QTemporaryDir dir;
        const auto file = [&](const char* name, const QByteArray& d) {
            QFile f(dir.filePath(QString::fromLatin1(name)));
            if (!f.open(QIODevice::WriteOnly)) qFatal("cannot write");
            f.write(d);
            return f.fileName();
        };
        auto* d = load(b, "qrc:/wb/content/PdfImportDialog.qml");
        connect(b.services.import, &IContentImport::pdfNeedsChoice, d, [d](const QString& path, int pages, bool locked) {
            QMetaObject::invokeMethod(d, "ask", Q_ARG(QVariant, path), Q_ARG(QVariant, pages), Q_ARG(QVariant, locked));
        });
        QSignalSpy added(b.services.import, &IContentImport::added);
        const QString open = file("Lecture 3.pdf", samples::pdf(QList<samples::Page>(12)));
        const QString locked = file("Bank statement.pdf", samples::pdf({{}, {}}, "pw"));
        b.services.import->addFiles({open, locked}, {30, 40});               // two questions, one after the other
        QTRY_VERIFY(d->property("opened").toBool());
        QObject* overlay = b.view.contentItem();
        QCOMPARE(d->property("pages").toInt(), 12);
        b.settled().save("pdf-all.png");
        auto* range = find(overlay, "range");
        auto* accept = find(overlay, "accept");
        click(b, find(overlay, "some"));
        QVERIFY(!find(overlay, "all")->property("checked").toBool());
        QVERIFY(!accept->isEnabled());
        range->setProperty("text", "3-40");
        QVERIFY(!accept->isEnabled());
        b.settled().save("pdf-wrong-range.png");
        range->setProperty("text", "2-4, 9");
        b.settled().save("pdf-range.png");
        QVERIFY(accept->isEnabled());
        click(b, accept);
        QTRY_COMPARE(added.count(), 1);
        QCOMPARE(b.doc().count(), 4);
        QCOMPARE(b.doc().inOrder()[3]->as<PdfPageData>()->page, 8);
        QCOMPARE(b.doc().inOrder()[0]->origin, QPointF(30, 40));             // where the file was dropped
        // The protected file
        QTRY_VERIFY(d->property("opened").toBool() && d->property("path").toString() == locked);
        auto* password = find(overlay, "password");
        QTRY_VERIFY(password->isVisible());
        b.settled().save("pdf-locked.png");
        password->setProperty("text", "no");
        click(b, accept);
        QTRY_VERIFY(!d->property("message").toString().isEmpty());
        b.settled().save("pdf-wrong-password.png");
        password->setProperty("text", "pw");
        click(b, accept);
        QTRY_COMPARE(d->property("pages").toInt(), 2);
        b.settled().save("pdf-unlocked.png");
        click(b, accept);
        QTRY_COMPARE(added.count(), 2);
        QCOMPARE(b.doc().count(), 6);
        QTRY_VERIFY(!d->property("visible").toBool());
        QCOMPARE(password->property("text").toString(), QString());
        QTest::qWait(200);
        b.services.router->setTool(Device::Mouse, ToolId::Emoji, {{"code", "1f600"}});
        b.drag(QList<QPointF>{QPointF(250, 200)});                           // the canvas gets presses again
        QCOMPARE(b.doc().count(), 7);
    }
    void noWarnings() {
        warnings.removeIf([](const QString& s) { return s.contains(u"This plugin does not support") || s.contains(u"QTest"); });
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(u'\n')));
    }
};
WB_TEST_MAIN(T)
#include "test_qml.moc"
