#include "BoardFactory.h"
#include "TestMain.h"
#include <QImage>
#include <QSignalSpy>
using namespace wb;
class T : public QObject {
    Q_OBJECT
private slots:
    void planning() {
        wbtest::Modules m;
        auto& e = *m.services.exporter;
        QVERIFY(e.plan({}, {}).area.isEmpty());
        BoardSnapshot b;
        b.objects = {wbtest::emoji({0, 0})};
        const auto p = e.plan(b, {ExportFormat::Png, {}, 2, false});
        QCOMPARE(p.area, QRectF(-80, -80, 160, 160));    // 64 units and a margin of 48
        QCOMPARE(p.pixels, QSize(320, 320));
        QVERIFY(!p.reduced);
        b.objects << wbtest::emoji({40000, 0});
        const auto q = e.plan(b, {ExportFormat::Png, {}, 2, false});
        QVERIFY(q.reduced && !q.note.isEmpty() && q.pixels.width() <= 16384);
        QCOMPARE(q.area.left(), -32 - 0.05 * 40064);
    }
    void png() {
        wbtest::Modules m;
        AssetMap a;
        auto b = wbtest::oneOfEach(a);
        b.style.background = 0xff305070;
        const auto s = m.board(b, a);
        auto& e = *m.services.exporter;
        QSignalSpy done(&e, &IExporter::finished), failed(&e, &IExporter::failed);
        const QString path = m.dir.filePath(QStringLiteral("a.png"));
        e.start(s->snapshot(), s->assets(), {ExportFormat::Png, path, 1, false});
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 20000);
        QVERIFY(failed.isEmpty() && !e.busy());
        const QImage i(path);
        QCOMPARE(i.size(), e.plan(b, {ExportFormat::Png, path, 1, false}).pixels);
        QCOMPARE(i.pixelColor(2, 2), QColor(0xff305070));
        e.start(s->snapshot(), s->assets(), {ExportFormat::Png, QStringLiteral("Z:/no/such/folder/a.png"), 1, false});
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 20000);
        e.cancel();
    }
};
WB_TEST_MAIN(T)
#include "test_export.moc"
