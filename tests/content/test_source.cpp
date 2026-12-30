// Delivering pictures: levels, sharpness, memory, order of work, painting.
#include "Reading.h"
#include "ImageCompare.h"
#include "Samples.h"
#include <QPdfWriter>
#include <QtConcurrentRun>
#include <cmath>
using namespace samples;
using namespace wb::content;
namespace {
ObjectPtr object(QPointF at, decltype(Object::data) d) { Object o; o.origin = at; o.data = std::move(d); return makeObject(std::move(o)); }
ObjectPtr imageOf(IAssetStore& a, const QByteArray& d, QSize px, QSizeF size = {}) {
    return object({}, ImageData{a.put(d, mimeOf(formatOf(d))), size.isEmpty() ? QSizeF(px) : size, px});
}
// Average difference between neighbours: high for sharp edges.
double detail(const QImage& i) {
    double sum = 0;
    for (int y = 0; y < i.height(); ++y) for (int x = 1; x < i.width(); ++x) { const double d = qGray(i.pixel(x, y)) - qGray(i.pixel(x - 1, y)); sum += d * d; }
    return sum / (double(i.width()) * i.height());
}
}  // namespace
class T : public QObject {
    Q_OBJECT
private slots:
    void levels() {
        Board b;
        const auto o = imageOf(b.assets(), encoded(photo({1600, 1200}), "JPG"), {1600, 1200});
        QSignalSpy ready(&b.source(), &IContentSource::ready);
        QVERIFY(b.source().picture(*o, {100, 75}, {}, b.assets()).isNull());
        QTRY_COMPARE(ready.count(), 1);
        QCOMPARE(ready[0][0].value<ObjectId>(), o->id);
        QCOMPARE(b.source().picture(*o, {100, 75}, {}, b.assets()).size(), QSize(100, 75));
        QCOMPARE(b.source().picture(*o, {80, 60}, {}, b.assets()).size(), QSize(100, 75));    // no new work
        QCOMPARE(b.source().jobsStarted(), 1);
        QCOMPARE(b.source().picture(*o, {101, 75}, {}, b.assets()).size(), QSize(100, 75));   // the best so far
        QTRY_COMPARE(ready.count(), 2);
        QCOMPARE(b.source().picture(*o, {101, 75}, {}, b.assets()).size(), QSize(200, 150));
        QCOMPARE(finalPicture(b.source(), *o, b.assets(), {9000, 9000}).size(), QSize(1600, 1200));  // never more than there is
        QCOMPARE(finalPicture(b.source(), *o, b.assets(), {10, 7}).size(), QSize(12, 9));            // large ones are left again
    }
    void onlyTheNewestWish() {
        Board b;
        const auto o = imageOf(b.assets(), encoded(photo({3000, 3000}), "PNG"), {3000, 3000});
        for (int px : {90, 180, 370, 700, 1400}) b.source().picture(*o, {px, px}, {}, b.assets());
        const QImage i = finalPicture(b.source(), *o, b.assets(), {1400, 1400});
        QCOMPARE(i.size(), QSize(1500, 1500));
        QCOMPARE(b.source().jobsStarted(), 2);                        // the first and the last
    }
    void sharedWork() {
        Board b;
        QVector<ObjectPtr> v;
        for (int i = 0; i < 50; ++i) v << object({}, EmojiData{i % 2 ? "1f600" : "2764-fe0f", 64});
        QSignalSpy ready(&b.source(), &IContentSource::ready);
        for (const auto& o : v) b.source().picture(*o, {64, 64}, {}, b.assets());
        QTRY_COMPARE(ready.count(), 50);
        QCOMPARE(b.source().jobsStarted(), 2);
        for (const auto& o : v) QCOMPARE(b.source().picture(*o, {64, 64}, {}, b.assets()).size(), QSize(64, 64));
    }
    void unknownAndDamaged() {
        Board b;
        const auto emoji = object({}, EmojiData{"1f9999", 64});
        const auto missing = object({}, ImageData{QByteArray(32, 'x'), {100, 100}, {100, 100}});
        const auto broken = object({}, PdfPageData{b.assets().put("%PDF-1.4 nothing", "application/pdf"), 0, {100, 100}});
        const auto noPage = object({}, PdfPageData{b.assets().put(samples::pdf({{}}), "application/pdf"), 7, {100, 100}});
        for (const auto& o : {emoji, missing, broken, noPage}) {
            const QImage i = finalPicture(b.source(), *o, b.assets(), {64, 64});
            QVERIFY(!i.isNull());
            QVERIFY(qAlpha(i.pixel(i.width() / 4, i.height() / 2)) == 255);
            QVERIFY(qAlpha(painted(b.source(), *o, b.assets(), {64, 64}).pixel(16, 32)) == 255);
            const int jobs = b.source().jobsStarted();
            QVERIFY(!b.source().picture(*o, {64, 64}, {}, b.assets()).isNull());
            QCOMPARE(b.source().jobsStarted(), jobs);                 // not tried again and again
        }
    }
    // A picture of a live room is asked for before its file has been downloaded.
    void fileArrivesLater() {
        struct Late final : IAssetStore {
            IAssetStore* real = nullptr;
            std::atomic_bool here = false;
            AssetHash put(const QByteArray& d, const QString& m) override { return real->put(d, m); }
            QByteArray get(const AssetHash& h) const override { return here ? real->get(h) : QByteArray(); }
            QString mime(const AssetHash& h) const override { return here ? real->mime(h) : QString(); }
            bool pending(const AssetHash&) const override { return !here; }
        } store;
        Board b;
        store.real = &b.assets();
        const QByteArray svg = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 10 10'><rect width='10' height='10' fill='#f00'/></svg>";
        QImage red(800, 800, QImage::Format_RGB32);
        red.fill(Qt::red);
        const auto image = imageOf(store, encoded(red, "PNG"), {800, 800});
        const auto drawing = imageOf(store, svg, {800, 800});
        const auto page = object({}, PdfPageData{store.put(samples::pdf({{100, 100}}), "application/pdf"), 0, {800, 800}});
        const QList<QSize> sizes{{50, 50}, {200, 200}, {800, 800}};
        const QRectF part(-400, -400, 200, 200);
        for (const auto& o : {image, drawing, page}) {
            for (const QSize s : sizes) {
                const QImage i = finalPicture(b.source(), *o, store, s);
                QVERIFY(!i.isNull() && i.pixelColor(i.width() / 8, i.height() / 2) != QColor(Qt::red));
            }
            finalPicture(b.source(), *o, store, {400, 400}, part);
        }
        store.here = true;
        for (const auto& o : {image, drawing, page}) {
            const auto *i = o->as<ImageData>();
            b.source().assetChanged(i ? i->asset : o->as<PdfPageData>()->asset);
        }
        // At every zoom level, also the ones that were on the screen before. Compared with a source that never saw it missing.
        Board fresh;
        for (const auto& o : {image, drawing, page}) {
            const QImage direct = painted(fresh.source(), *o, store, {800, 800});
            for (const QSize s : sizes) {
                const QImage i = finalPicture(b.source(), *o, store, s);
                if (o != page) QCOMPARE(i.pixelColor(i.width() / 8, i.height() / 2), QColor(Qt::red));
                QVERIFY(wbtest::compare(i.scaled(800, 800).convertToFormat(QImage::Format_RGB32), direct.convertToFormat(QImage::Format_RGB32)).changed < 0.05);
            }
            const QImage i = finalPicture(b.source(), *o, store, {400, 400}, part);
            QVERIFY(wbtest::compare(i.convertToFormat(QImage::Format_RGB32), direct.copy(0, 0, 200, 200).scaled(400, 400).convertToFormat(QImage::Format_RGB32)).changed < 0.05);
        }
        fresh.source().release(store);
        b.source().release(store);
    }
    // The file arrives while the picture is being made without it.
    void fileArrivesMeanwhile() {
        struct Slow final : IAssetStore {
            IAssetStore* real = nullptr;
            mutable std::atomic_int reads = 0;
            std::atomic_bool go = false;
            AssetHash put(const QByteArray& d, const QString& m) override { return real->put(d, m); }
            QByteArray get(const AssetHash& h) const override {
                if (reads++ > 0) return real->get(h);
                while (!go) QThread::msleep(1);
                return {};
            }
            QString mime(const AssetHash& h) const override { return real->mime(h); }
        } store;
        Board b;
        store.real = &b.assets();
        QImage red(400, 400, QImage::Format_RGB32);
        red.fill(Qt::red);
        const auto o = imageOf(store, encoded(red, "PNG"), {400, 400});
        QVERIFY(b.source().picture(*o, {50, 50}, {}, store).isNull());
        QTRY_COMPARE(int(store.reads), 1);
        b.source().assetChanged(o->as<ImageData>()->asset);
        store.go = true;
        QCOMPARE(finalPicture(b.source(), *o, store, {50, 50}).pixelColor(6, 25), QColor(Qt::red));
        b.source().release(store);
    }
    void textIsSharpAtHighZoom() {
        Board b;
        const QSizeF size(595 * 96 / 72.0, 842 * 96 / 72.0);
        const auto o = object({}, PdfPageData{b.assets().put(samples::pdf({{595, 842, 0, "Sharp text"}}), "application/pdf"), 0, size});
        const QRectF part(-size.width() / 2 + 50, -40, 80, 60);       // around the text; 800 x 600 pixels at 1000 %
        const QImage whole = finalPicture(b.source(), *o, b.assets(), size.toSize());
        const QImage first = b.source().picture(*o, {800, 600}, part, b.assets());
        QVERIFY(!first.isNull());                                     // at once, blurred
        const QImage i = finalPicture(b.source(), *o, b.assets(), {800, 600}, part);
        QCOMPARE(i.size(), QSize(800, 600));
        i.save("pdf-1000-percent.png");
        // From black to white within two pixels at the edges of letters
        int edges = 0, soft = 0;
        for (int y = 0; y < 600; y += 3) for (int x = 3; x < 797; ++x) {
            const int l = qGray(i.pixel(x - 2, y)), r = qGray(i.pixel(x + 2, y));
            if (std::abs(l - r) > 200) ++edges;
            if (qGray(i.pixel(x, y)) > 40 && qGray(i.pixel(x, y)) < 215) ++soft;
        }
        qInfo("edges %d, soft pixels %d, detail %.1f, blurred %.1f", edges, soft, detail(i), detail(first.scaled(800, 600)));
        QVERIFY(edges > 300);
        QVERIFY(soft < edges);
        QVERIFY(detail(i) > 2 * detail(first.scaled(800, 600, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)));
        // The region shows the same place as the whole page, and painting agrees
        const auto centre = [&](const QImage& p, double unitsPerPixel, QPointF at) {
            QPointF sum; double n = 0;
            for (int y = 0; y < p.height(); ++y) for (int x = 0; x < p.width(); ++x) {
                const QPointF q = at + QPointF(x + 0.5, y + 0.5) * unitsPerPixel;
                if (part.contains(q)) { const double w = 255 - qGray(p.pixel(x, y)); sum += q * w; n += w; }
            }
            return sum / n;
        };
        const QImage page = b.source().picture(*o, (size * 2).toSize(), {}, b.assets()), sharp = finalPicture(b.source(), *o, b.assets(), (size * 2).toSize());
        QVERIFY(!page.isNull());
        const QPointF off = centre(i, 0.1, part.topLeft()) - centre(sharp, size.width() / sharp.width(), QPointF(-size.width() / 2, -size.height() / 2));
        qInfo("moved by %.3f %.3f units", off.x(), off.y());
        QVERIFY(std::hypot(off.x(), off.y()) < 0.3);
        QImage direct(800, 600, QImage::Format_ARGB32_Premultiplied);
        direct.fill(Qt::white);
        { QPainter p(&direct); p.scale(10, 10); p.translate(-part.topLeft()); b.source().paint(p, *o, b.assets()); }
        QVERIFY(wbtest::compare(direct, i).changed < 0.01);
        // Reaching over the edge: transparent there
        const QImage over = finalPicture(b.source(), *o, b.assets(), {200, 200}, {-size.width() / 2 - 50, -size.height() / 2 - 50, 100, 100});
        QCOMPARE(qAlpha(over.pixel(20, 20)), 0);
        QCOMPARE(over.pixelColor(180, 180), QColor(Qt::red));
        QVERIFY(whole.width() >= size.width() - 1);
    }
    void imageRegions() {
        Board b;
        const QImage original = photo({1000, 800});
        const auto o = imageOf(b.assets(), encoded(original, "PNG"), {1000, 800}, {500, 400});
        const QImage i = finalPicture(b.source(), *o, b.assets(), {200, 100}, {-250, -200, 100, 50});
        QCOMPARE(i.size(), QSize(200, 100));
        QCOMPARE(i.convertToFormat(QImage::Format_RGB32), original.copy(0, 0, 200, 100));
        const auto e = object({}, EmojiData{"1f600", 64});
        const QImage part = finalPicture(b.source(), *e, b.assets(), {320, 320}, {-32, -32, 32, 32});
        QVERIFY(wbtest::compare(part, painted(b.source(), *e, b.assets(), {640, 640}).copy(0, 0, 320, 320)).changed < 0.005);
    }
    void memoryLimit() {
        Board b;
        QVector<ObjectPtr> photos;
        for (int i = 0; i < 200; ++i) photos << imageOf(b.assets(), encoded(photo({1600, 1200}, i), "JPG", 60), {1600, 1200});
        QSignalSpy ready(&b.source(), &IContentSource::ready);
        for (const auto& o : photos) b.source().picture(*o, {1600, 1200}, {}, b.assets());    // 1.5 GB altogether
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 200, 60000);
        const auto& cache = b.source().cache();
        qInfo("at most %.0f MB, now %.0f MB", cache.mostBytes() / 1048576.0, cache.bytes() / 1048576.0);
        QVERIFY(cache.bytes() > 200 * 1024 * 1024 && cache.mostBytes() <= PictureCache::Limit);
        // All 200 visible at once at a fitting size: everything stays in memory
        for (const auto& o : photos) b.source().picture(*o, {180, 140}, {}, b.assets());
        QTRY_VERIFY_WITH_TIMEOUT(ready.count() >= 390, 60000);
        QTest::qWait(200);
        const int jobs = b.source().jobsStarted();
        for (const auto& o : photos) QVERIFY(!b.source().picture(*o, {180, 140}, {}, b.assets()).isNull());
        QVERIFY(b.source().jobsStarted() - jobs <= 3);
        b.source().release(b.assets());
        QCOMPARE(cache.bytes(), 0);
    }
    void releasing() {
        struct Watched final : IAssetStore {
            IAssetStore* real = nullptr;
            std::atomic_bool closed = false;
            mutable std::atomic_int late = 0, reads = 0;
            AssetHash put(const QByteArray& d, const QString& m) override { return real->put(d, m); }
            QByteArray get(const AssetHash& h) const override { if (closed) ++late; QThread::msleep(20); ++reads; if (closed) ++late; return real->get(h); }
            QString mime(const AssetHash& h) const override { return real->mime(h); }
        } store;
        Board b;
        store.real = &b.assets();
        QVector<ObjectPtr> v;
        for (int i = 0; i < 20; ++i) v << imageOf(store, encoded(photo({500, 500}, i), "PNG"), {500, 500});
        for (int i = 0; i < 5; ++i) v << object({}, PdfPageData{store.put(samples::pdf({{}, {}}), "application/pdf"), i % 2, {100, 100}});
        QSignalSpy ready(&b.source(), &IContentSource::ready);
        for (const auto& o : v) b.source().picture(*o, {500, 500}, {}, store);
        QTRY_VERIFY(store.reads > 2);
        b.source().release(store);
        store.closed = true;
        const auto n = ready.count();
        QTest::qWait(300);
        QCOMPARE(int(store.late), 0);
        QCOMPARE(ready.count(), n);
        QCOMPARE(b.source().cache().bytes(), 0);
    }
    void paintingVector() {
        Board b;
        const QByteArray svg = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 10 10'><circle cx='5' cy='5' r='5' fill='#f00'/></svg>";
        const auto emoji = object({}, EmojiData{"1f600", 64}), drawing = imageOf(b.assets(), svg, {100, 100});
        const QByteArray png = encoded(photo({640, 480}), "PNG");
        const auto image = imageOf(b.assets(), png, {640, 480}, {64, 48});
        const auto page = object({}, PdfPageData{b.assets().put(samples::pdf({{144, 72}}), "application/pdf"), 0, {192, 96}});
        const auto written = [&](const Object& o) {
            QByteArray d;
            QBuffer buffer(&d);
            buffer.open(QIODevice::WriteOnly);
            QPdfWriter w(&buffer);
            QPainter p(&w);
            p.translate(500, 500);
            b.source().paint(p, o, b.assets());
            p.end();
            return d;
        };
        QVERIFY(!written(*emoji).contains("/Subtype /Image"));
        QVERIFY(!written(*drawing).contains("/Subtype /Image"));
        const QByteArray d = written(*image);
        QVERIFY(d.contains("/Width 640") && d.contains("/Height 480"));         // original resolution
        const QByteArray e = written(*page);
        QVERIFY(e.contains("/Width 600") && e.contains("/Height 300"));         // 300 dots per inch
    }
    void paintingFromThreads() {
        AssetMap a;
        QVector<ObjectPtr> v{wbtest::image({}, a, {300, 200}), wbtest::pdfPage({}, a), wbtest::emoji({})};
        Board b({}, a);
        const auto expected = painted(b.source(), *v[1], b.assets(), {200, 280});
        QVector<QFuture<bool>> f;
        for (int t = 0; t < 6; ++t) f << QtConcurrent::run([&] {
            for (int k = 0; k < 30; ++k) for (const auto& o : v) if (painted(b.source(), *o, b.assets(), {200, 280}).isNull()) return false;
            return painted(b.source(), *v[1], b.assets(), {200, 280}) == expected;
        });
        for (int k = 0; k < 30; ++k) for (const auto& o : v) { b.source().picture(*o, {200 + k * 9, 280}, {}, b.assets()); QCoreApplication::processEvents(); }
        for (auto& r : f) QVERIFY(r.result());
    }
    void emojiTool() {
        Board b;
        const auto tool = b.modules.services.newTool(ToolId::Emoji);
        b.context->options = {{"code", "2764-fe0f"}};
        const auto send = [&](Phase p, QPointF at) { tool->event({Device::Mouse, p, b.canvas.toScreen(at), at}, *b.context); };
        send(Phase::Hover, {1, 1});
        send(Phase::Press, {10, 10});
        QCOMPARE(b.canvas.preview.size(), 1);
        QCOMPARE(b.doc().count(), 0);
        send(Phase::Move, {30, 40});
        send(Phase::Release, {30, 40});
        QVERIFY(b.canvas.preview.isEmpty());
        QCOMPARE(b.doc().count(), 1);
        const auto o = b.doc().inOrder()[0];
        QCOMPARE(o->origin, QPointF(30, 40));
        QCOMPARE(o->as<EmojiData>()->size, 64.f);
        QCOMPARE(o->as<EmojiData>()->code, QStringLiteral("2764-fe0f"));
        send(Phase::Press, {0, 0});
        tool->cancel(*b.context);
        send(Phase::Release, {0, 0});
        QVERIFY(b.canvas.preview.isEmpty());
        QCOMPARE(b.doc().count(), 1);
        send(Phase::Press, {100, 0});                                 // still active
        send(Phase::Release, {100, 0});
        QCOMPARE(b.doc().count(), 2);
    }
};
WB_TEST_MAIN(T)
#include "test_source.moc"
