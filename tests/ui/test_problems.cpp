// Failing saves, damaged boards, boards open elsewhere, view-only boards, closing, export.
#include "UiTest.h"
#include "WindowEvents.h"
using namespace wbtest;

class T : public QObject {
    Q_OBJECT
private slots:
    void saveFailureBar() {
        UiTest t;
        QVERIFY(t.openBoard(emptyBoard()));
        QVERIFY(!t.find("saveFailure"));
        t.session()->set(SaveState::Failing);
        t.settle();
        QVERIFY(t.find("saveFailure"));
        t.settle(1500);
        QVERIFY(t.find("saveFailure"));                   // stays
        t.session()->set(SaveState::Saving);              // another try is no success yet
        t.settle(700);
        QVERIFY(t.find("saveFailure"));
        t.session()->set(SaveState::Saved);
        t.settle();
        QVERIFY(!t.find("saveFailure"));
        // A short "saving" is not shown, a long one is.
        QObject* state = t.find("saveState");
        QVERIFY(state);
        t.session()->set(SaveState::Saving);
        t.session()->set(SaveState::Saved);
        t.settle(700);
        QVERIFY(!t.find("saveFailure"));
        NO_WARNINGS;
    }
    void leavingWhileFailing() {
        UiTest t;
        QVERIFY(t.openBoard(emptyBoard()));
        t.session()->set(SaveState::Failing);
        QVERIFY(t.click("back"));
        QVERIFY(t.opened("problemDialog"));
        QVERIFY(t.session());
        QVERIFY(t.click("problemClose"));                 // stay
        QVERIFY(t.session());
        // closing the window asks as well
        QVERIFY(!t.window->close());
        t.settle();
        QVERIFY(t.window->isVisible());
        QVERIFY(t.opened("problemDialog"));
        QVERIFY(t.click("problemLeave"));
        QTRY_VERIFY(!t.window->isVisible());
        QVERIFY(!t.session());
        NO_WARNINGS;
    }
    void closingSavesAndMakesThumbnail() {
        UiTest t;
        QVERIFY(t.openBoard(emptyBoard()));
        t.doc().apply({"x", {{nullptr, stroke({0, 0}, {100, 50})}}, {}, {}});
        t.text->begin(newId());
        QVERIFY(t.window->close());
        QVERIFY(!t.session());
        QCOMPARE(t.text->commits, 1);
        QVERIFY(!t.library->boards().first().thumbnail.isEmpty());
        NO_WARNINGS;
    }
    void damaged() {
        UiTest t;
        t.library->add(emptyBoard("Broken"), {});
        t.library->problem = OpenProblem::Damaged;
        t.library->problemText = "The file cannot be read.";
        t.library->backup = QDateTime::currentMSecsSinceEpoch() - 3600'000;
        t.settle();
        QVERIFY(t.click("card"));
        QTRY_VERIFY(t.opened("problemDialog"));
        QVERIFY(t.find("home"));
        QVERIFY(t.click("problemRestore"));
        QTRY_VERIFY(t.session());
        QCOMPARE(t.library->restored, 1);
        NO_WARNINGS;
    }
    void damagedWithoutBackupAndInUse() {
        UiTest t;
        t.library->add(emptyBoard("Broken"), {});
        t.settle();
        for (const auto p : {OpenProblem::Damaged, OpenProblem::InUse, OpenProblem::Missing, OpenProblem::Failed}) {
            t.library->problem = p;
            t.library->problemText = "Reason";
            QVERIFY(t.click("card"));
            QTRY_VERIFY(t.opened("problemDialog"));
            t.settle();
            QVERIFY(!t.find("problemRestore"));
            QVERIFY(t.click("problemClose"));
            QVERIFY(!t.opened("problemDialog"));
            QVERIFY(t.find("home"));
        }
        NO_WARNINGS;
    }
    void loadingAppearsOnlyWhenSlow() {
        UiTest t;
        t.library->add(emptyBoard("Slow"), {});
        t.settle();
        t.library->openDelayMs = 700;
        // The opening blocks this thread, so the picture is judged by the frames drawn meanwhile.
        std::atomic<int> frames = 0;
        connect(t.window, &QQuickWindow::frameSwapped, this, [&] { ++frames; }, Qt::DirectConnection);
        QVERIFY(t.click("card"));
        QTRY_VERIFY(t.session());
        QVERIFY2(frames > 10, qPrintable(QString::number(frames)));   // the display was animated while blocked
        t.settle();
        QVERIFY(!t.find("loading"));
        NO_WARNINGS;
    }
    void messageOfAnOpenedBoard() {
        UiTest t;
        t.library->problemText = "2 damaged objects could not be read. The rest is complete.";
        QVERIFY(t.openBoard(emptyBoard()));
        QVERIFY(t.find("message"));
        QCOMPARE(t.find("message")->property("text").toString(), t.library->problemText);
        QVERIFY(!t.opened("problemDialog"));
        NO_WARNINGS;
    }
    void messagesOfTheRouter() {
        UiTest t({1200, 760}, "WinTab is not available.");         // before there is a window
        QTRY_VERIFY(t.find("message"));
        QCOMPARE(t.find("message")->property("text").toString(), QStringLiteral("WinTab is not available."));
        t.router->tell("Second");                                    // no board open
        t.settle();
        QCOMPARE(t.find("message")->property("text").toString(), QStringLiteral("Second"));
        QVERIFY(t.click("settings"));
        t.router->tell("Third");
        t.settle();
        QCOMPARE(t.find("message")->property("text").toString(), QStringLiteral("Third"));
        NO_WARNINGS;
    }
    void viewOnly() {
        UiTest t;
        t.library->viewOnly = true;
        BoardSnapshot s = emptyBoard();
        s.objects = {stroke({0, 0}, {100, 0})};
        QVERIFY(t.openBoard(s));
        QVERIFY(!t.find("toolbar"));
        QVERIFY(!t.find("undo"));
        QVERIFY(t.find("message"));
        t.key(Qt::Key_A, Qt::ControlModifier);
        t.key(Qt::Key_Delete);
        t.key(Qt::Key_X, Qt::ControlModifier);
        t.key(Qt::Key_W, Qt::AltModifier);
        t.key(Qt::Key_1);
        QCOMPARE(t.doc().count(), 1);
        QCOMPARE(t.router->tool(Device::Mouse), ToolId::Pan);
        QVERIFY(t.find("export"));
        NO_WARNINGS;
    }
    void exporting() {
        UiTest t;
        QTemporaryDir dir;
        BoardSnapshot s = emptyBoard("a/b: c?");
        QVERIFY(t.openBoard(s));
        QVERIFY(t.click("export"));
        QVERIFY(t.opened("exportDialog"));
        QVERIFY(!t.find("exportStart")->isEnabled());     // nothing on the board
        QVERIFY(t.click("exportCancel"));
        t.doc().apply({"x", {{nullptr, stroke({0, 0}, {100, 50})}}, {}, {}});
        QVERIFY(t.click("export"));
        QVERIFY(t.find("exportStart")->isEnabled());
        QObject* exports = t.engine->singletonInstance<QObject*>("Whiteboard.Ui", "Exports");
        QVERIFY(exports);
        QUrl suggested;
        QMetaObject::invokeMethod(exports, "suggestedFile", Q_RETURN_ARG(QUrl, suggested));
        QCOMPARE(suggested.fileName(), QStringLiteral("a b c.png"));
        const QString path = dir.filePath("out.png");
        QMetaObject::invokeMethod(exports, "start", Q_ARG(QUrl, QUrl::fromLocalFile(dir.filePath("out"))));
        t.settle();
        QCOMPARE(exports->property("state").toString(), QStringLiteral("done"));
        QVERIFY(QFile::exists(path));
        QVERIFY(t.find("exportFolder"));
        QVERIFY(t.click("exportCancel"));
        QVERIFY(!t.opened("exportDialog"));
        // A failing export: the reason appears and another try is possible.
        QVERIFY(t.click("export"));
        exports->setProperty("format", "pdf");
        t.exporter->refuse = true;
        QMetaObject::invokeMethod(exports, "start", Q_ARG(QUrl, QUrl::fromLocalFile(dir.filePath("out.pdf"))));
        t.settle();
        QCOMPARE(exports->property("state").toString(), QStringLiteral("failed"));
        QVERIFY(t.find("exportStart"));
        // Cancelled while running: back to the choices, unless the file was finished at that moment.
        t.exporter->refuse = false;
        t.exporter->hold = true;
        for (const bool finished : {false, true}) {
            t.exporter->finishInCancel = finished;
            QMetaObject::invokeMethod(exports, "start", Q_ARG(QUrl, QUrl::fromLocalFile(dir.filePath("c.pdf"))));
            QCOMPARE(exports->property("state").toString(), QStringLiteral("busy"));
            t.settle();
            QVERIFY(!t.find("exportStart"));                       // no second export meanwhile
            const int starts = t.exporter->starts;
            QMetaObject::invokeMethod(exports, "start", Q_ARG(QUrl, QUrl::fromLocalFile(dir.filePath("d.pdf"))));
            QCOMPARE(t.exporter->starts, starts);
            QCOMPARE(exports->property("state").toString(), QStringLiteral("busy"));
            QVERIFY(t.click("exportCancel"));
            QCOMPARE(exports->property("state").toString(), finished ? QStringLiteral("done") : QStringLiteral("ready"));
            QVERIFY(t.opened("exportDialog"));
        }
        QVERIFY(t.click("exportCancel"));
        // A PDF of a very large board is made smaller: the dialog says so and still exports.
        t.exporter->note = "The page is made smaller.";
        QVERIFY(t.click("export"));
        QCOMPARE(exports->property("format").toString(), QStringLiteral("pdf"));
        t.settle();
        bool shown = false;
        UiTest::walk(t.popup("exportDialog")->property("contentItem").value<QQuickItem*>(), [&](QQuickItem* i) {
            if (i->isVisible() && i->property("text").toString() == t.exporter->note) shown = true;
        });
        QVERIFY(shown);
        QVERIFY(t.find("exportStart")->isEnabled());
        QVERIFY(!exports->property("sizeText").toString().contains("pixels"));
        // Closing the board stops an export first.
        t.exporter->finishInCancel = false;
        QMetaObject::invokeMethod(exports, "start", Q_ARG(QUrl, QUrl::fromLocalFile(dir.filePath("c.pdf"))));
        QVERIFY(t.exporter->busy());
        QMetaObject::invokeMethod(t.engine->singletonInstance<QObject*>("Whiteboard.Ui", "App"), "showHome");
        t.settle();
        QVERIFY(!t.exporter->busy());
        NO_WARNINGS;
    }
    void saveCopy() {
        UiTest t;
        QVERIFY(t.openBoard(emptyBoard()));
        QObject* app = t.engine->singletonInstance<QObject*>("Whiteboard.Ui", "App");
        QMetaObject::invokeMethod(app, "saveCopy", Q_ARG(QUrl, QUrl::fromLocalFile("C:/x/copy")));
        QCOMPARE(t.session()->copies, QStringList("C:/x/copy.wboard"));
        t.settle();
        QVERIFY(t.find("message"));
        NO_WARNINGS;
    }
};
WB_TEST_MAIN(T)
#include "test_problems.moc"
