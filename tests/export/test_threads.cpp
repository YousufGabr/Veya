// Many threads draw the same objects at once. Each type on its own row, so a failure names the culprit.
#include "ExportKit.h"
#include <QtConcurrent>
using namespace exportkit;
class T : public QObject {
    Q_OBJECT
    Bench m;
private slots:
    void drawing_data() {
        QTest::addColumn<int>("object");
        const auto b = everything(m.assets);
        for (int i = 0; i < b.objects.size(); ++i) QTest::addRow("%d type %d", i, int(b.objects[i]->type())) << i;
    }
    void drawing() {
        QFETCH(int, object);
        BoardSnapshot b = everything(m.assets);
        b.objects = {b.objects[object]};
        const QRectF area = worldBounds(*b.objects[0]);
        const QImage alone = m.reference(b, area, 1);
        QList<int> n(b.objects[0]->type() == ObjectType::PdfPage ? 8 : 200);
        std::atomic<int> wrong{0};
        QtConcurrent::blockingMap(n, [&](int&) { if (wbtest::compare(m.reference(b, area, 1), alone, 1).changed > 0) ++wrong; });
        QCOMPARE(wrong.load(), 0);
    }
};
WB_TEST_MAIN(T)
#include "test_threads.moc"
