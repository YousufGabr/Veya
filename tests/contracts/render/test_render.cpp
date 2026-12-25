#include "TestBoard.h"
using namespace wb;
static bool close(QColor a, QColor b, int t = 40) {
    return std::abs(a.red() - b.red()) < t && std::abs(a.green() - b.green()) < t && std::abs(a.blue() - b.blue()) < t;
}
class T : public QObject {
    Q_OBJECT
private slots:
    void view() {
        wbtest::TestBoard b;
        b.canvas->setView({{123, -45}, 2.5}, false);
        for (QPointF p : {QPointF(0, 0), QPointF(800, 600), QPointF(333, 44)}) QVERIFY(QLineF(b.canvas->toScreen(b.canvas->toBoard(p)), p).length() < 1e-6);
        QCOMPARE(b.canvas->toScreen({123, -45}), QPointF(400, 300));
        const QPointF fixed = b.canvas->toBoard({100, 100});
        b.canvas->zoomAt({100, 100}, 1.7);
        QVERIFY(QLineF(b.canvas->toBoard({100, 100}), fixed).length() < 1e-6);
        b.canvas->zoomAt({100, 100}, 1000);
        QCOMPARE(b.canvas->view().zoom, MaxZoom);
        b.canvas->zoomAt({100, 100}, 1e-9);
        QCOMPARE(b.canvas->view().zoom, MinZoom);
        QCOMPARE(b.canvas->item()->property("zoom").toDouble(), MinZoom);
    }
    void drawing() {
        wbtest::TestBoard b;
        const auto line = wbtest::stroke({-100, 0}, {100, 0}, Texture::Pen, 20, 0xffc00000);
        QVERIFY(close(b.pixel(b.settled(), {0, 0}), Qt::white));
        b.doc().apply({{}, {{nullptr, line}}, {}, {}});
        QVERIFY(close(b.pixel(b.settled(), {0, 0}), QColor(0xffc00000)));
        b.canvas->setHidden({line->id});
        QVERIFY(close(b.pixel(b.settled(), {0, 0}), Qt::white));
        b.canvas->setHidden({});
        b.canvas->lift({line->id}, QTransform::fromTranslate(0, 100));
        QImage i = b.settled();
        QVERIFY(close(b.pixel(i, {0, 0}), Qt::white) && close(b.pixel(i, {0, 100}), QColor(0xffc00000)));
        b.canvas->drop();
        b.canvas->setPreview({recolored(b.doc().object(line->id), 0xff00a000)});
        QVERIFY(close(b.pixel(b.settled(), {0, 0}), QColor(0xff00a000)));
        b.canvas->setPreview({});
        QVERIFY(close(b.pixel(b.settled(), {0, 0}), QColor(0xffc00000)));
        b.doc().undo();
        QVERIFY(close(b.pixel(b.settled(), {0, 0}), Qt::white));
        b.doc().apply({{}, {}, std::pair{BoardStyle{}, BoardStyle{0xff203040, Pattern::None, 32}}, {}});
        QVERIFY(close(b.pixel(b.settled(), {0, 0}), QColor(0xff203040)));
    }
    void liveInk() {
        wbtest::TestBoard b;
        LiveInk l;
        l.origin = {-100, 0};
        l.stroke = {Texture::Pen, 0xff0000c0, 20, {}};
        for (int i = 0; i <= 40; ++i) l.stroke.points << InkPoint{i * 5.f, 0, 0.5f};
        b.canvas->setLive(&l);
        QVERIFY(close(b.pixel(b.settled(), {0, 0}), QColor(0xff0000c0)));
        b.canvas->setLive(nullptr);
        QVERIFY(close(b.pixel(b.settled(), {0, 0}), Qt::white));
    }
    void highlighterKeepsTextReadable() {
        wbtest::TestBoard b;
        b.doc().apply({{}, {{nullptr, wbtest::stroke({0, -100}, {0, 100}, Texture::Pen, 20, 0xff000000)}}, {}, {}});
        for (int i = 0; i < 2; ++i) b.doc().apply({{}, {{nullptr, wbtest::stroke({-100, 0}, {100, 0}, Texture::Highlighter, 40, 0xffffe600)}}, {}, {}});
        const QImage i = b.settled();
        QVERIFY(close(b.pixel(i, {0, 0}), Qt::black));
        QVERIFY(close(b.pixel(i, {60, 0}), QColor(0xffffe600)));   // twice over does not darken
    }
    void everythingDrawsAndFits() {
        AssetMap a;
        const auto s = wbtest::oneOfEach(a);
        wbtest::TestBoard b(s, a);
        b.canvas->fitContent(false);
        const QRectF seen(b.canvas->toBoard({0, 0}), b.canvas->toBoard({800, 600}));
        QVERIFY(seen.contains(b.doc().contentBounds()));
        const QImage i = b.settled();
        i.save(QStringLiteral("render-one-of-each.png"));
        QImage thumb;
        b.canvas->requestThumbnail({320, 200}, [&](QImage t) { thumb = t; });
        QTRY_VERIFY(!thumb.isNull());
        QVERIFY(thumb.width() <= 320 && thumb.height() <= 200);
    }
};
WB_TEST_MAIN(T)
#include "test_render.moc"
