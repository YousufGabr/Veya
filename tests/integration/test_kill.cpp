// The app is ended at random moments while it is used. The board must open as it was at some moment, and nothing
// that was reported as saved may be missing.
#include "Whole.h"
#include <QProcess>
using namespace wb;
using namespace wbtest;

class T : public QObject {
    Q_OBJECT
private slots:
    void randomEnds() {
        const quint32 seed = QRandomGenerator::global()->generate();
        qInfo("seed %u", seed);
        QRandomGenerator random(seed);
        int most = 0, steps = 0;
        QTemporaryDir dir;
        for (int round = 0; round < 10; ++round) {
            Modules::clear();
            const QString folder = dir.filePath(QStringLiteral("Boards%1").arg(round));
            QUuid id;
            {
                Modules m;
                m.services.library->setFolder(folder, false);
                const auto r = m.services.library->create(QStringLiteral("Board"), m.services.settings->backgroundPresets().first().style, m.services.settings->penPresets().first().pens);
                QVERIFY(r);
                id = *r.value;
            }
            QProcess p;
            p.setProcessChannelMode(QProcess::ForwardedErrorChannel);
            p.start(QCoreApplication::applicationDirPath() + QStringLiteral("/integration_helper.exe"),
                    {QCoreApplication::applicationName(), folder, id.toString(), QString::number(random.generate())});
            QVERIFY(p.waitForStarted());
            QByteArray out;
            while (!out.contains("ready")) { QVERIFY2(p.waitForReadyRead(20000), "helper does not start"); out += p.readAllStandardOutput(); }
            QTest::qSleep(random.bounded(200, 2500));
            QVERIFY2(p.state() == QProcess::Running, "the app ended by itself");
            p.kill();
            QVERIFY(p.waitForFinished());
            out += p.readAllStandardOutput();
            QList<QByteArray> states;
            qsizetype saved = 0;
            for (const QByteArray& line : out.split('\n')) {
                if (!line.endsWith('\r')) continue;                             // cut off
                const QByteArray l = line.trimmed();
                if (l.startsWith("state ")) states << l.mid(6);
                else if (l == "saved") saved = states.size() - 1;
            }
            Modules::clear();
            Modules m;
            m.services.library->setFolder(folder, false);
            QCOMPARE(m.services.library->boards().size(), 1);
            const auto r = m.services.library->open(id);
            QVERIFY2(r.session, qPrintable(r.error));
            const QByteArray now = digest(r.session->document());
            const qsizetype at = states.lastIndexOf(now);
            // The very last change may be on disk although its line was not printed any more.
            if (at < 0) qInfo("round %d: a state after the last printed one, or an unknown one", round);
            QVERIFY2(at >= saved || at < 0, qPrintable(QStringLiteral("state %1, but %2 was saved, of %3").arg(at).arg(saved).arg(states.size())));
            if (at < 0) ++unknown; else most = std::max(most, int(states.size() - 1 - at));
            steps += int(states.size());
        }
        qInfo("%d changes, at most %d of the last ones lost, %d unknown", steps, most, unknown);
        QVERIFY(steps > 100);
        QVERIFY(unknown <= 1);
    }
private:
    int unknown = 0;
};
WB_TEST_MAIN(T)
#include "test_kill.moc"
