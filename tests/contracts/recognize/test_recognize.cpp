#include "BoardFactory.h"
#include "TestMain.h"
#include <cmath>
using namespace wb;
class T : public QObject {
    Q_OBJECT
private slots:
    void holding() {
        wbtest::Modules m;
        const auto h = m.services.newHold();
        QCOMPARE(h->holdAtUs(), -1);
        for (int i = 0; i < 40; ++i) h->add({i * 5.0, 0}, i * 5000);
#ifdef WB_REAL_RECOGNIZE
        for (int i = 0; i < 100; ++i) h->add({195 + (i % 2) * 0.7, 0.4}, 200000 + i * 5000);
        QVERIFY(h->holdAtUs() > 0 && h->holdAtUs() < 900000);
#endif
        h->reset();
        QCOMPARE(h->holdAtUs(), -1);
    }
    void shapesUseThePen() {
        wbtest::Modules m;
        const PenProfile pen{newId(), {}, Texture::Ink, 7, 0xff445566};
        QVector<QPointF> line, circle;
        for (int i = 0; i <= 80; ++i) {
            line << QPointF(i * 4, i * 2 + std::sin(i * 0.5));
            const double a = i / 80.0 * 6.2832;
            circle << QPointF(400 + 100 * std::cos(a), 300 + 98 * std::sin(a));
        }
        for (const auto& pts : {line, circle}) {
            const auto r = m.services.shapes->recognize(pts, pen, 0, {});
#ifdef WB_REAL_RECOGNIZE
            QVERIFY(r);
            QCOMPARE(r->shape.kind, pts == line ? ShapeKind::Line : ShapeKind::Ellipse);
#endif
            if (!r) continue;
            QCOMPARE(r->shape.thickness, 7.f);
            QCOMPARE(r->shape.color, 0xff445566u);
            QCOMPARE(r->shape.texture, Texture::Ink);
            const auto a = m.services.shapes->adjust(*r, pts.last(), pts.last() + QPointF(40, 30), false);
            QCOMPARE(a.shape.kind, r->shape.kind);
        }
        QVERIFY(!m.services.shapes->recognize({}, pen, 0, {}));
        QVERIFY(!m.services.shapes->recognize({{1, 1}}, pen, 0, {}));
    }
    void scribbleSparesPictures() {
        wbtest::Modules m;
        AssetMap a;
        Document d;
        const auto image = wbtest::image({0, 0}, a, {200, 100}), pdf = wbtest::pdfPage({0, 0}, a);
        const auto word = wbtest::stroke({-60, 0}, {60, 0});
        d.apply({{}, {{nullptr, image}, {nullptr, pdf}, {nullptr, word}}, {}, {}});
        StrokeData s{Texture::Pen, 0xff000000, 3, {}};
        for (int i = 0; i < 12; ++i) for (int k = 0; k < 20; ++k) {
            const float f = k / 20.f;
            s.points << InkPoint{i % 2 ? 90 - 180 * f : -90 + 180 * f, (i + f) * 4 - 24, 0.5f};
        }
        Object o; o.data = s;
        const auto scribble = recentred(std::move(o));
        d.apply({{}, {{nullptr, scribble}}, {}, {}});
        const auto r = m.services.scribble->detect(*d.object(scribble->id), d);
#ifdef WB_REAL_RECOGNIZE
        QVERIFY(r);
        QCOMPARE(*r, QVector<ObjectId>{word->id});
#endif
        if (r) QVERIFY(!r->contains(image->id) && !r->contains(pdf->id) && !r->contains(scribble->id));
    }
};
WB_TEST_MAIN(T)
#include "test_recognize.moc"
