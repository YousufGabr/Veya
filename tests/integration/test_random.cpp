// About 30 minutes' worth of use, played quickly. No crash, no growing memory, and document, file and canvas agree.
#include "RandomUse.h"
#include <QElapsedTimer>
#include <windows.h>
#include <psapi.h>
using namespace wb;
using namespace wbtest;

class T : public QObject {
    Q_OBJECT
    static double megabytes() {
        PROCESS_MEMORY_COUNTERS_EX m{};
        GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof m);
        return double(m.PrivateUsage) / 1e6;
    }
private slots:
    void cleanup() { QVERIFY2(qmlProblems().isEmpty(), qPrintable(qmlProblems().join(u'\n'))); }
    void openAndClose() {                                   // must not cost memory each time
        Modules::clear();
        QTemporaryDir dir;
        Whole w(dir.filePath("Boards"));
        const auto id = w.services->library->create(QStringLiteral("Board"), w.services->settings->backgroundPresets().first().style, w.services->settings->penPresets().first().pens);
        QVERIFY(id);
        QVector<double> memory;
        for (int n = 0; n < 40; ++n) {
            QVERIFY(w.open(*id.value));
            w.app->showHome();
            QTRY_VERIFY(!w.isOpen());
            QTest::qWait(150);
            if (n % 10 == 9) memory << megabytes();
        }
        qInfo() << "MB after 10, 20, 30, 40 times:" << memory;
        QVERIFY(memory.last() < memory.first() + 12);
    }
    void longUse() {
        const int Boards = std::max(3, qEnvironmentVariableIntValue("WB_BOARDS") ? qEnvironmentVariableIntValue("WB_BOARDS") : 6), Actions = 150;   // 900 actions, one each second; the test runs twice
        const quint32 seed = qEnvironmentVariableIsSet("WB_SEED") ? qEnvironmentVariable("WB_SEED").toUInt() : quint32(WB_PART);
        Modules::clear();
        QTemporaryDir dir;
        Whole w(dir.filePath("Boards"));
        // The home screen is full from the start, so that further boards need no further cards.
        for (int n = 0; n < 40; ++n) QVERIFY(w.services->library->create(QStringLiteral("Old %1").arg(n), w.services->settings->backgroundPresets().first().style, w.services->settings->penPresets().first().pens));
        QVector<double> memory;
        QElapsedTimer t;
        t.start();
        for (int n = 0; n < Boards; ++n) {
            w.app->createBoard();
            QTRY_VERIFY(w.isOpen() && !w.app->loading());
            QTest::qWait(300);
            const QUuid id = w.board->session()->boardId();
            {
                RandomUse use(w, seed * 1000 + n);
                if (qEnvironmentVariableIsSet("WB_KINDS")) {          // e.g. "0-34": only writing
                    const auto v = qEnvironmentVariable("WB_KINDS").split(u'-');
                    use.kinds = {v[0].toInt(), v[1].toInt()};
                }
                for (int i = 0; i < Actions; ++i) use.step();
            }
            w.key(Qt::Key_Escape);
            w.services->textEditing->commit();
            w.services->router->setTool(Device::Mouse, ToolId::Select);
            w.key(Qt::Key_Escape);
            w.canvas().fitContent(false);
            const auto now = contents(w.doc(), true);
            const QPointer<Document> doc(&w.doc());
            const BoardStyle style = w.doc().style();
            const QImage before = w.settled();
            // The picture of a new canvas is the truth: it knows nothing of the changes.
            w.app->showHome();
            QTRY_VERIFY(!w.isOpen());
            QTest::qWait(400);
            memory << megabytes();
            QVERIFY2(!doc, "a closed board stays in memory");
            QVERIFY(w.open(id));
            QCOMPARE(contents(w.doc(), true), now);
            QCOMPARE(w.doc().style(), style);
            w.canvas().fitContent(false);
            const QImage after = w.settled();
            const QRect middle(200, 120, 700, 480);
            const double d = difference(before.copy(middle), after.copy(middle));
            if (d >= 0.0005) { before.save(QStringLiteral("random-%1-%2-before.png").arg(seed).arg(n)); after.save(QStringLiteral("random-%1-%2-after.png").arg(seed).arg(n)); }
            if (n == 0) after.save(QStringLiteral("random-%1.png").arg(seed));
            qInfo("board %d: %lld objects, difference %.4f %%, %.0f MB, %lld s", n, qint64(now.size()), d * 100, memory.last(), t.elapsed() / 1000);
            QVERIFY(d < 0.0005);
            w.app->showHome();
            QTRY_VERIFY(!w.isOpen());
            QTest::qWait(400);
        }
// Previews and fonts of the visible cards fill up at first; measured over 75 boards it levels off.
        QVERIFY2(memory.last() < memory[1] + 15 * Boards, "memory grows");
    }
};
WB_TEST_MAIN(T)
#include "test_random.moc"
