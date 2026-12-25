#include "TestBoard.h"
#include <QPainter>
#include <QSignalSpy>
using namespace wb;
class T : public QObject {
    Q_OBJECT
private slots:
    void pictures() {
        AssetMap a;
        wbtest::Modules m;
        const auto image = wbtest::image({0, 0}, a), pdf = wbtest::pdfPage({0, 0}, a), emoji = wbtest::emoji({0, 0});
        const auto s = m.board({}, a);
        for (const auto& o : {image, pdf, emoji}) {
            QImage i = m.services.content->picture(*o, {128, 128}, {}, s->assets());
            for (int t = 0; i.isNull() && t < 100; ++t) { QTest::qWait(50); i = m.services.content->picture(*o, {128, 128}, {}, s->assets()); }
            QVERIFY(!i.isNull());
            QImage p(200, 200, QImage::Format_ARGB32_Premultiplied);
            p.fill(Qt::transparent);
            QPainter q(&p);
            q.translate(100, 100);
            const QSizeF z = localBounds(*o).size();
            q.scale(180 / std::max(z.width(), z.height()), 180 / std::max(z.width(), z.height()));
            m.services.content->paint(q, *o, s->assets());
            q.end();
            int filled = 0;
            for (int y = 0; y < 200; ++y) for (int x = 0; x < 200; ++x) filled += qAlpha(p.pixel(x, y)) > 0;
            QVERIFY(filled > 5000);
        }
        m.services.content->release(s->assets());
        QVERIFY(m.services.content->emojiSvg(QStringLiteral("nonsense")).isEmpty());
    }
    void importing() {
        wbtest::TestBoard b;
        QSignalSpy added(b.services.import, &IContentImport::added), failed(b.services.import, &IContentImport::failed);
        QImage i(40, 30, QImage::Format_RGB32);
        i.fill(Qt::red);
        b.services.import->addImage(i, {100, 50});
        QTRY_COMPARE(added.count(), 1);
        QCOMPARE(b.doc().count(), 1);
        const auto o = b.doc().inOrder().first();
        QCOMPARE(o->type(), ObjectType::Image);
        QCOMPARE(o->as<ImageData>()->pixels, QSize(40, 30));
        QVERIFY(!b.session->assets().get(o->as<ImageData>()->asset).isEmpty());
        b.services.import->addFiles({b.modules.dir.filePath(QStringLiteral("does/not/exist.png"))}, {});
        QTRY_VERIFY(!failed.isEmpty());
        QCOMPARE(b.doc().count(), 1);
        QVERIFY(b.services.newTool(ToolId::Emoji));
    }
};
WB_TEST_MAIN(T)
#include "test_content.moc"
