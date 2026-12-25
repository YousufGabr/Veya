// Which pictures are asked for, how much memory they may take, and boards with very many parts.
#include "RenderBoard.h"
using namespace wb;
using namespace wb::render;
struct Source : IContentSource {
    struct Call { ObjectId id; QSize size; QRectF region; };
    QVector<Call> calls;
    bool empty = false;
    std::function<QRgb(const Object&, QRectF)> color = [](const Object&, QRectF) { return 0xff00a000; };
    QImage picture(const Object& o, QSize px, QRectF region, IAssetStore&) override {
        calls << Call{o.id, px, region};
        if (empty) return {};
        QImage i(px, QImage::Format_ARGB32_Premultiplied);
        i.fill(color(o, region));
        return i;
    }
    void paint(QPainter&, const Object&, IAssetStore&) override {}
    QByteArray emojiSvg(const QString&) const override { return {}; }
    void release(IAssetStore&) override {}
};
class T : public QObject {
    Q_OBJECT
private slots:
    void sizes() {
        wbtest::Modules m;
        const auto session = m.board();
        IAssetStore& assets = session->assets();
        auto grave = std::make_shared<Graveyard>();
        Pictures p(grave);
        Source s;
        Object page;
        page.data = PdfPageData{{}, 0, {600, 800}};
        const auto o = makeObject(page);
        const auto ask = [&](double scale, QRectF seen) { s.calls.clear(); p.refresh({{o, scale, seen}}, s, assets); return s.calls; };
        auto c = ask(1, {-1000, -1000, 2000, 2000});
        QCOMPARE(int(c.size()), 1);
        QCOMPARE(c[0].size, QSize(600, 800));            // exact at 100 %
        QVERIFY(c[0].region.isEmpty());
        QVERIFY(ask(0.9, {-1000, -1000, 2000, 2000}).isEmpty() && ask(0.6, {-1000, -1000, 2000, 2000}).isEmpty());   // steps of two
        QCOMPARE(ask(1.5, {-1000, -1000, 2000, 2000})[0].size, QSize(1200, 1600));
        QCOMPARE(ask(0.4, {-1000, -1000, 2000, 2000})[0].size, QSize(300, 400));
        const QRectF seen(-60, 40, 120, 80);
        c = ask(10, seen);                               // far inside a page: a moderate whole, and the visible part
        QCOMPARE(int(c.size()), 2);
        QVERIFY(c[0].size.height() <= 2048);
        QVERIFY(c[1].region.contains(seen) && c[1].region.width() < 300);
        QVERIFY(c[1].size.width() >= c[1].region.width() * 10 && c[1].size.width() < 4200);
        QVERIFY(ask(10, seen.translated(2, 2)).isEmpty());
        QCOMPARE(int(ask(10, seen.translated(150, 0)).size()), 1);
        QVERIFY(p.shown(o->id).region);
        ask(1, {-1000, -1000, 2000, 2000});
        QVERIFY(!p.shown(o->id).region);
        QVERIFY(p.ready(o->id) && !p.ready(newId()));    // a better one has arrived
        QCOMPARE(int(ask(1, {-1000, -1000, 2000, 2000}).size()), 1);
        const auto before = p.shown(o->id).whole;
        s.empty = true;
        QCOMPARE(int(ask(2, {-1000, -1000, 2000, 2000}).size()), 1);
        QCOMPARE(p.shown(o->id).whole, before);          // the old one stays until there is something better
        Object small;                                    // never more pixels than an image has
        small.data = ImageData{{}, {400, 300}, {200, 150}};
        s.calls.clear();
        p.refresh({{makeObject(small), 8, {-200, -150, 400, 300}}}, s, assets);
        QCOMPARE(s.calls[0].size, QSize(200, 150));
        // A photo of 80 megapixels: whole pictures are limited, so the visible part is asked for as soon as it has more to show.
        Object photo;
        photo.data = ImageData{{}, {1000, 800}, {10000, 8000}};
        const auto big = makeObject(photo);
        const auto look = [&](double scale, QRectF at) { s.calls.clear(); p.refresh({{big, scale, at}}, s, assets); return s.calls; };
        QCOMPARE(int(look(2, {-500, -400, 1000, 800}).size()), 1);
        for (double scale : {4.0, 8.0, 10.0, 20.0}) {
            const QRectF at(-1920 / scale, -1080 / scale, 3840 / scale, 2160 / scale);      // a 4K screen
            c = look(scale, at);
            QVERIFY(!c.isEmpty() && c.last().region.contains(at.intersected({-500, -400, 1000, 800})));
            const double sharp = c.last().size.width() / c.last().region.width();
            QVERIFY2(sharp >= std::min(scale, 10.0) * 0.7 && sharp < 10.1, qPrintable(QString::number(sharp)));   // up to every pixel of the photo
            for (const auto& x : c) QVERIFY(x.size.width() <= 8192 && x.size.height() <= 8192 && qint64(x.size.width()) * x.size.height() <= 32000000);
        }
    }
    void memory() {
        wbtest::Modules m;
        const auto session = m.board();
        Pictures p(std::make_shared<Graveyard>());
        Source s;
        QVector<Pictures::Wanted> all;
        for (int i = 0; i < 60; ++i) {
            Object o;
            o.data = ImageData{{}, {2000, 2000}, {2000, 2000}};
            p.refresh({{makeObject(o), 1, {-1000, -1000, 2000, 2000}}}, s, session->assets());   // one after the other
            QVERIFY(p.bytes() <= Pictures::Limit);
            all << Pictures::Wanted{makeObject(o), 1, {-1000, -1000, 2000, 2000}};
        }
        p.refresh(all, s, session->assets());            // all visible at once: less sharp, but within the limit
        QVERIFY(p.bytes() <= Pictures::Limit);
        for (const auto& w : all) QVERIFY(p.shown(w.object->id).whole);
    }
    void betterPictureAppears() {
        wbtest::TestBoard b;
        IContentSource* const original = b.services.content;
        Source s;
        s.empty = true;
        s.color = [](const Object&, QRectF r) { return r.isEmpty() ? 0xffc00000 : 0xff0000c0; };
        b.services.content = &s;
        Object page;
        page.data = PdfPageData{{}, 0, {600, 800}};
        const auto o = makeObject(page);
        b.doc().apply({{}, {{nullptr, o}}, {}, {}});
        QCOMPARE(b.pixel(wbtest::finished(b), {0, 0}), QColor(Qt::white));
        s.empty = false;
        emit original->ready(o->id);
        QTRY_COMPARE(b.pixel(b.grab(), {0, 0}), QColor(0xffc00000));
        b.canvas->setView({{0, 0}, 8}, false);
        QTRY_COMPARE(b.pixel(b.grab(), {0, 0}), QColor(0xff0000c0));   // the sharp part covers the view
        QCOMPARE(b.pixel(b.grab(), {49, 36}), QColor(0xff0000c0));
        b.canvas->setSession(nullptr);
        b.services.content = original;
        b.canvas->setSession(b.session.get());
    }
    void manyParts() {                                   // textures in turn: every stroke is a drawing call of its own
        BoardSnapshot s;
        QByteArray z;
        for (int i = 0; i < 3000; ++i) {
            Object o = *wbtest::stroke({(i % 60) * 12.0, (i / 60) * 11.0}, {(i % 60) * 12.0 + 8, (i / 60) * 11.0}, i % 2 ? Texture::Pen : Texture::Highlighter, 6, 0xff2060c0);
            o.z = z = Document::zBetween(z, {});
            s.objects << makeObject(std::move(o));
        }
        wbtest::TestBoard b(s);
        b.canvas->setView({{355, 270}, 1}, false);
        const QImage i = wbtest::finished(b);
        i.save(QStringLiteral("many-parts.png"));
        for (int k = 0; k < 3000; ++k) QCOMPARE(b.pixel(i, {(k % 60) * 12.0 + 4, (k / 60) * 11.0}), QColor(0xff2060c0));
    }
    void manyTexts() {
        BoardSnapshot s;
        QByteArray z;
        for (int i = 0; i < 600; ++i) {
            Object o = *(i % 3 ? wbtest::textBox({(i % 20) * 120.0, (i / 20) * 60.0}, QStringLiteral("HHHHHHHH")) : wbtest::stroke({(i % 20) * 120.0 - 40, (i / 20) * 60.0}, {(i % 20) * 120.0 + 40, (i / 20) * 60.0}));
            o.z = z = Document::zBetween(z, {});
            s.objects << makeObject(std::move(o));
        }
        wbtest::TestBoard b(s, {}, {1200, 900});
        b.canvas->setView({{1140, 870}, 0.45}, false);
        QElapsedTimer clock;
        clock.start();
        wbtest::finished(b);
        qInfo() << "600 texts after" << clock.elapsed() << "ms";
        const QImage i = b.settled();                    // text nodes are made over several frames
        i.save(QStringLiteral("many-texts.png"));
        // At this size there must be letters everywhere: dark strokes and gaps, not even bars.
        for (int k = 0; k < 600; ++k) if (k % 3) {
            const QPoint c = b.at({(k % 20) * 120.0, (k / 20) * 60.0}).toPoint();
            int dark = 255, light = 0;
            for (int x = -12; x < 12; ++x) { const int v = i.pixelColor(c.x() + x, c.y() + 2).red(); dark = std::min(dark, v); light = std::max(light, v); }
            QVERIFY2(light - dark > 60, qPrintable(QString::number(k)));
        }
        std::atomic<int> frames = 0;
        QTest::qWait(300);
        connect(&b.view, &QQuickWindow::afterRendering, &b.view, [&] { ++frames; }, Qt::DirectConnection);
        QTest::qWait(500);
        QCOMPARE(frames.load(), 0);
        b.canvas->setView({{1140, 870}, 0.1}, false);    // now bars
        QVERIFY(b.settled() != i);
    }
};
WB_TEST_MAIN(T)
#include "test_content.moc"
