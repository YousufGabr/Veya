#include "BoardFactory.h"
#include "Document.h"
#include "Grain.h"
#include "PdfiumThread.h"
#include "TestMain.h"
#include <QCborMap>
#include <cmath>
#include <fpdfview.h>
using namespace wb;

class ModelTest : public QObject {
    Q_OBJECT
private slots:
    void ids() {
        QUuid last;
        for (int i = 0; i < 20000; ++i) {
            const QUuid id = newId();
            QVERIFY(id.toRfc4122() > last.toRfc4122());
            QCOMPARE(int(id.toRfc4122()[6] & 0xf0), 0x70);
            last = id;
        }
    }
    void codecRoundTrip() {
        AssetMap assets;
        for (const auto& o : wbtest::oneOfEach(assets).objects) {
            const auto r = decodeObject(encodeObject(*o));
            QVERIFY2(r, qPrintable(r.error));
            QVERIFY(wbtest::same(**r.value, *o));
            QCOMPARE((*r.value)->type(), o->type());
        }
        QRandomGenerator g(7);
        for (int i = 0; i < 3000; ++i) {
            const auto o = wbtest::randomObject(g, &assets);
            const auto r = decodeObject(encodeObject(*o));
            QVERIFY2(r, qPrintable(r.error));
            QVERIFY(wbtest::same(**r.value, *o));
        }
    }
    void lineStyles() {
        for (const LineStyle s : {LineStyle::Solid, LineStyle::Dashed, LineStyle::Dotted}) {
            Object o = *wbtest::shape(ShapeKind::Polygon, {0, 0}, {80, 40}, 2);
            std::get<ShapeData>(o.data).style = s;
            const auto r = decodeObject(encodeObject(o));
            QVERIFY(r);
            QCOMPARE((*r.value)->as<ShapeData>()->style, s);
            QCOMPARE(encodeObject(**r.value), encodeObject(o));
            QVERIFY((*r.value)->unknown.isEmpty());
        }
    }
    void unknownFieldsSurvive() {
        QCborMap m = QCborValue::fromCbor(encodeObject(*wbtest::emoji({1, 2}))).toMap();
        m[99] = QStringLiteral("newer");
        QCborMap data = m[9].toMap();
        data[77] = 5;
        m[9] = data;
        const auto r = decodeObject(QCborValue(m).toCbor());
        QVERIFY2(r, qPrintable(r.error));
        const QCborMap again = QCborValue::fromCbor(encodeObject(**r.value)).toMap();
        QCOMPARE(again[99].toString(), QStringLiteral("newer"));
        QCOMPARE(again[9].toMap()[77].toInteger(), 5);
    }
    void damagedDataIsRejected() {
        AssetMap assets;
        QRandomGenerator g(3);
        const auto objects = wbtest::oneOfEach(assets).objects;
        int accepted = 0;
        for (int i = 0; i < 60000; ++i) {
            QByteArray b = encodeObject(*objects[g.bounded(int(objects.size()))]);
            if (i % 3 == 0) b.truncate(g.bounded(int(b.size())));
            else for (int k = 0, n = 1 + g.bounded(6); k < n; ++k) b[g.bounded(int(b.size()))] = char(g.bounded(256));
            const auto r = decodeObject(b);
            if (!r) { QVERIFY(!r.error.isEmpty()); continue; }
            ++accepted;
            const QRectF w = worldBounds(**r.value);
            QVERIFY(std::isfinite(w.x()) && std::isfinite(w.width()));
            QVERIFY(decodeObject(encodeObject(**r.value)));
        }
        QVERIFY(accepted < 60000);
        QVERIFY(!decodeObject({}));
        QVERIFY(!decodeObject(QByteArray(100000, '\x9f')));   // deeply nested
    }
    void stylesAndPens() {
        const BoardStyle s{0xff102030, Pattern::Grid, 40};
        QCOMPARE(*decodeStyle(encodeStyle(s)).value, s);
        BoardStyle strong = s;
        strong.opacity = 0.75f;
        QCOMPARE(*decodeStyle(encodeStyle(strong)).value, strong);
        QVERIFY(patternOpacity(s) > 0 && patternOpacity(s) < 0.3 && patternOpacity(strong) == 0.75);
        // Automatic is not written, so boards that never used it keep their hash.
        const QCborMap plain{{0, qint64(s.background)}, {1, 2}, {2, 40.0}};
        QCOMPARE(encodeStyle(s), QCborValue(plain).toCbor());
        QCborMap wrong = plain;
        wrong[3] = 1.5;
        QVERIFY(!decodeStyle(QCborValue(wrong).toCbor()));
        QVector<PenProfile> pens{{newId(), QStringLiteral("A"), Texture::Ink, 5, 0xff112233}};
        QCOMPARE(*decodePens(encodePens(pens)).value, pens);
        QVERIFY(!decodePens(encodePens({})));
        QVERIFY(!decodePens(encodePens(QVector<PenProfile>(11, pens[0]))));
    }
    void turning() {
        QRandomGenerator g(5);
        for (int i = 0; i < 200; ++i) {
            const auto o = wbtest::randomObject(g);
            ObjectPtr p = o;
            double sum = 0;
            for (int k = 0; k < 20; ++k) { const double d = g.generateDouble() * 90; sum += d; p = rotated(p, d, {100, 50}); }
            p = rotated(p, -sum, {100, 50});
            QVERIFY(QLineF(p->origin, o->origin).length() < 1e-6);
            const double diff = std::remainder(p->rotation - o->rotation, 360);
            QVERIFY(std::abs(diff) < 1e-6);
        }
    }
    void resizing() {
        const auto s = wbtest::stroke({0, 0}, {100, 50}, Texture::Pen, 4);
        const auto thickness = [](const ObjectPtr& o) { return o->as<StrokeData>() ? o->as<StrokeData>()->thickness : o->as<ShapeData>()->thickness; };
        const auto box = wbtest::shape(ShapeKind::Polygon, {50, 50}, {100, 100}, 4);
        QCOMPARE(thickness(resized(s, 2, 2, {}, ThicknessPolicy::HandwritingOnly)), 8.f);
        QCOMPARE(thickness(resized(box, 2, 2, {}, ThicknessPolicy::HandwritingOnly)), 4.f);
        QCOMPARE(thickness(resized(s, 2, 2, {}, ThicknessPolicy::Never)), 4.f);
        QCOMPARE(thickness(resized(box, 2, 2, {}, ThicknessPolicy::Everything)), 8.f);
        const auto big = resized(box, 3, 2, {0, 0}, ThicknessPolicy::Never);
        QCOMPARE(big->origin, QPointF(150, 100));
        QVERIFY(localBounds(*resized(box, -5, 0, {}, ThicknessPolicy::Never)).width() >= MinObjectSize);
        // A rotated object keeps its corner in place when resized from the opposite one.
        const auto turned = rotated(box, 30, box->origin);
        const QPointF corner = worldTransform(*turned).map(QPointF(-50, -50));
        const auto grown = resized(turned, 2, 1.5, corner, ThicknessPolicy::Never);
        QVERIFY(QLineF(worldTransform(*grown).map(QPointF(-100, -75)), corner).length() < 1e-6);
    }
    void protectedTypes() {
        for (auto m : {EraseMode::Normal, EraseMode::Object}) {
            QVERIFY(!isErasable(ObjectType::Image, m));
            QVERIFY(!isErasable(ObjectType::PdfPage, m));
            QVERIFY(isErasable(ObjectType::Stroke, m));
        }
        QVERIFY(isErasable(ObjectType::Note, EraseMode::Object));
        QVERIFY(!isErasable(ObjectType::Note, EraseMode::Normal));
        AssetMap a;
        const auto i = wbtest::image({}, a);
        QCOMPARE(recolored(i, 0xffff0000), i);
    }
    void grainCoversMoreWithPressure() {
        double light = 0, heavy = 0;
        for (int y = 0; y < 100; ++y) for (int x = 0; x < 100; ++x) {
            const float a = grain({x * 0.37, y * 0.37}, 0.1f), b = grain({x * 0.37, y * 0.37}, 0.9f);
            QVERIFY(a >= 0 && a <= 1 && b >= a - 1e-6f);
            light += a; heavy += b;
        }
        QVERIFY(light > 2000 && heavy > light * 1.2 && heavy < 10000);
    }
    void pdfiumThread() {
        const QByteArray pdf = wbtest::samplePdf(3);
        QVector<QFuture<int>> f;
        for (int i = 0; i < 20; ++i) f << PdfiumThread::instance().run([&pdf] {
            FPDF_DOCUMENT d = FPDF_LoadMemDocument64(pdf.constData(), size_t(pdf.size()), nullptr);
            const int n = d ? FPDF_GetPageCount(d) : -1;
            if (d) FPDF_CloseDocument(d);
            return n;
        });
        for (auto& x : f) QCOMPARE(x.result(), 3);
    }
};
WB_TEST_MAIN(ModelTest)
#include "test_model.moc"
