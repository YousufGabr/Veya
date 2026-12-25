#include "ContentBackend.h"
#include "Samples.h"
#include <numeric>
using namespace samples;
using namespace wb::content;
class T : public QObject {
    Q_OBJECT
private slots:
    void storedOnceAndUnchanged() {
        Board b;
        const QByteArray original = encoded(photo({300, 200}), "JPG");
        const QString f = b.file(QStringLiteral("a.jpg"), original);
        b.import().addFiles({f}, {0, 0});
        QTRY_COMPARE(b.added.count(), 1);
        b.import().addFiles({b.file(QStringLiteral("other name.jpg"), original), f}, {500, 0});
        QTRY_COMPARE(b.added.count(), 2);
        const auto all = b.doc().inOrder();
        QCOMPARE(all.size(), 3);
        for (const auto& o : all) QCOMPARE(o->as<ImageData>()->asset, all[0]->as<ImageData>()->asset);
        QCOMPARE(b.assets().get(all[0]->as<ImageData>()->asset), original);
        QCOMPARE(b.assets().mime(all[0]->as<ImageData>()->asset), QStringLiteral("image/jpeg"));
        b.doc().undo();                                   // two files, one step
        QCOMPARE(b.doc().count(), 1);
    }
    void formats() {
        Board b;
        const QImage i = photo({40, 30});
        const QByteArray gif = QByteArray::fromBase64("R0lGODlhAgACAIABAP8AAP///yH5BAEKAAEALAAAAAACAAIAAAICRF4AOw==");
        const QByteArray svg = "<svg xmlns='http://www.w3.org/2000/svg' width='120' height='60'><rect width='120' height='60' fill='#00f'/></svg>";
        const QStringList files{b.file("1.png", encoded(i, "PNG")), b.file("2.jpg", encoded(i, "JPG")), b.file("3.bmp", encoded(i, "BMP")),
                                b.file("4.gif", gif), b.file("5.svg", svg), b.file("wrong extension.txt", encoded(i, "PNG"))};
        b.import().addFiles(files, {0, 0});
        QTRY_COMPARE(b.added.count(), 1);
        QVERIFY2(b.failed.isEmpty(), qPrintable(b.failed.value(0).value(0).toString()));
        QStringList kinds;
        for (const auto& o : b.doc().inOrder()) kinds << b.assets().mime(o->as<ImageData>()->asset);
        QCOMPARE(kinds, QStringList({"image/png", "image/jpeg", "image/bmp", "image/gif", "image/svg+xml", "image/png"}));
        const auto s = b.doc().inOrder()[4];
        QCOMPARE(s->as<ImageData>()->size, QSizeF(120, 60));
        const QImage drawn = finalPicture(b.source(), *s, b.assets(), {400, 200});
        QVERIFY(drawn.width() >= 400);
        QCOMPARE(drawn.pixelColor(drawn.rect().center()), QColor(Qt::blue));
        b.import().addFiles({b.file("no.webp", QByteArray("RIFF\x20\0\0\0WEBPVP8 ", 16) + QByteArray(100, 'x')), b.file("text.png", "Hello"), b.file("empty.png", {}),
                             b.files.filePath("missing.png"), b.files.path()}, {});
        QTRY_COMPARE(b.failed.count(), 1);                // one message for all
        QCOMPARE(b.failed[0][0].toString().count(u'\n'), 3);
        QCOMPARE(b.doc().count(), 6);
    }
    void webp() {
        Board b;
        const QByteArray file = encoded(photo({200, 100}), "WEBP");
        QVERIFY(!file.isEmpty());
        b.import().addFiles({b.file("a.webp", file)}, {0, 0});
        QTRY_COMPARE(b.added.count(), 1);
        const auto o = b.doc().inOrder()[0];
        QCOMPARE(b.assets().mime(o->as<ImageData>()->asset), QStringLiteral("image/webp"));
        QCOMPARE(b.assets().get(o->as<ImageData>()->asset), file);
        QVERIFY(!finalPicture(b.source(), *o, b.assets(), {200, 100}).isNull());
        b.import().addFiles({b.file("cut.webp", file.left(file.size() / 2))}, {0, 0});
        QTRY_COMPARE(b.failed.count(), 1);
    }
    void placement() {
        Board b;                                          // 1000 x 800 visible
        b.import().addFiles({b.file("small.png", encoded(photo({200, 100}), "PNG"))}, {50, 60});
        QTRY_COMPARE(b.added.count(), 1);
        auto o = b.doc().inOrder()[0];
        QCOMPARE(o->origin, QPointF(50, 60));
        QCOMPARE(o->as<ImageData>()->size, QSizeF(200, 100));
        const QByteArray large = encoded(photo({4000, 2000}), "JPG");
        b.import().addFiles({b.file("large.jpg", large)}, {0, 0});
        QTRY_COMPARE(b.added.count(), 2);
        o = b.doc().inOrder()[1];
        QCOMPARE(o->as<ImageData>()->size, QSizeF(600, 300));
        QCOMPARE(o->as<ImageData>()->pixels, QSize(4000, 2000));
        b.canvas.v.zoom = 2;
        b.import().addFiles({b.files.filePath("large.jpg"), b.files.filePath("small.png"), b.files.filePath("large.jpg")}, {0, 0});
        QTRY_COMPARE(b.added.count(), 3);
        const auto all = b.doc().inOrder();
        QCOMPARE(all[2]->as<ImageData>()->size, QSizeF(300, 150));
        for (int i = 3; i < 5; ++i) QCOMPARE(worldBounds(*all[i]).left() - worldBounds(*all[i - 1]).right(), Gap);
        QVERIFY(std::abs(worldBounds(*all[2]).left() + worldBounds(*all[4]).right()) < 1e-6);
        QCOMPARE(all[3]->origin.y(), 0.0);
        QStringList many;
        for (int i = 0; i < 12; ++i) many << b.files.filePath(i % 2 ? "large.jpg" : "small.png");
        b.import().addFiles(many, {5000, 5000});
        QTRY_COMPARE(b.added.count(), 4);
        const auto ids = b.added[3][0].value<QVector<ObjectId>>();
        QCOMPARE(ids.size(), 12);
        for (int i = 0; i < 12; ++i) for (int k = 0; k < i; ++k)
            QVERIFY(!worldBounds(*b.doc().object(ids[i])).intersects(worldBounds(*b.doc().object(ids[k]))));
    }
    void turnedPhoto() {
        Board b;
        const QByteArray d = withRotation(encoded(photo({400, 200}), "JPG", 95), 6);
        b.import().addFiles({b.file("p.jpg", d)}, {});
        QTRY_COMPARE(b.added.count(), 1);
        const auto o = b.doc().inOrder()[0];
        QCOMPARE(o->as<ImageData>()->pixels, QSize(200, 400));
        for (const QImage& i : {finalPicture(b.source(), *o, b.assets(), {200, 400}), finalPicture(b.source(), *o, b.assets(), {50, 100}),
                                painted(b.source(), *o, b.assets(), {200, 400})}) {
            QCOMPARE(i.height(), 2 * i.width());
            QVERIFY(i.pixelColor(i.width() * 9 / 10, i.height() / 10).red() > 200);     // red was top left, now top right
            QVERIFY(i.pixelColor(i.width() * 9 / 10, i.height() * 9 / 10).green() > 200);
        }
    }
    void limits() {
        Board b;
        QFile big(b.files.filePath("big.jpg"));
        QVERIFY(big.open(QIODevice::WriteOnly) && big.resize(MaxFileBytes + 1));
        big.close();
        b.import().addFiles({big.fileName()}, {});
        QTRY_COMPARE(b.failed.count(), 1);
        QVERIFY(b.failed[0][0].toString().contains(u"100 MB"));
        QImage wide(20000, 10001, QImage::Format_Mono);
        wide.fill(0);
        b.import().addFiles({b.file("wide.png", encoded(wide, "PNG"))}, {});
        QTRY_COMPARE_WITH_TIMEOUT(b.failed.count(), 2, 20000);
        QVERIFY(b.failed[1][0].toString().contains(u"200 megapixels"));
        QImage ok(20000, 9990, QImage::Format_Mono);
        ok.fill(1);
        b.import().addFiles({b.file("ok.png", encoded(ok, "PNG"))}, {});
        QTRY_COMPARE_WITH_TIMEOUT(b.added.count(), 1, 30000);
        QCOMPARE(b.doc().count(), 1);
    }
    void safeSvgOnly() {
        const QString secret = QStringLiteral("file:///C:/secret.png");
        const QByteArray png = encoded(photo({8, 8}), "PNG").toBase64();
        const QByteArray in = R"~(<?xml version="1.0"?><!DOCTYPE svg [<!ENTITY c "#f00">]>
<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" xmlns:i="urn:x" width="100" height="100" onload="alert(1)">
<script>alert(1)</script><style>@import url(http://x/y.css); .a{fill:red}</style><style>.b{fill:lime}</style><i:foreign a="1"/>
<image xlink:href=")~" + secret.toUtf8() + R"~(" width="50" height="50"/><image href="http://example.com/a.png" width="9" height="9"/>
<image id="inside" xlink:href="data:image/png;base64,)~" + png + R"~(" width="10" height="10"/>
<image xlink:href="data:image/png;base64,)~" + QByteArray("<svg xmlns='http://www.w3.org/2000/svg'><image href='x.png'/></svg>").toBase64() + R"~(" width="5" height="5"/>
<use href="other.svg#a"/><use xlink:href="#curly"/><rect id="curly" fill="&c;" width="10" height="10"><animate attributeName="x" to="50" dur="1s" repeatCount="indefinite"/></rect>
<rect style="fill:url(http://x/#g)" width="1" height="1"/><rect class="b" x="50" y="50" width="50" height="50"/></svg>)~";
        const QByteArray out = safeSvg(in);
        for (const char* gone : {"script", "alert", "secret", "http://x", "example.com", "other.svg", "animate", "foreign", "@import"})
            QVERIFY2(!out.contains(gone), gone);
        QCOMPARE(out.count("<image"), 1);
        QVERIFY(out.contains("curly") && out.contains("#f00") && out.contains("data:image/png"));
        const QImage i = decode(in, {100, 100});
        QCOMPARE(i.pixelColor(75, 75), QColor(Qt::green));
        // Many copies of copies: must end quickly
        QByteArray nested = "<svg xmlns='http://www.w3.org/2000/svg' width='10' height='10'><g id='a0'><rect width='1' height='1'/></g>";
        for (int k = 1; k < 30; ++k) {
            nested += "<g id='a" + QByteArray::number(k) + "'>";
            for (int n = 0; n < 10; ++n) nested += "<use href='#a" + QByteArray::number(k - 1) + "'/>";
            nested += "</g>";
        }
        QElapsedTimer t;
        t.start();
        const auto r = inspect(nested + "</svg>");
        qInfo("nested copies: %lld ms, %s", t.elapsed(), qPrintable(r.error));
        QVERIFY(t.elapsed() < 5000);
    }
    void clipboardPicture() {
        Board b;
        QImage i(30, 20, QImage::Format_ARGB32);
        i.fill(QColor(10, 200, 30, 128));
        b.import().addImage(i, {5, 5});
        QTRY_COMPARE(b.added.count(), 1);
        const auto o = b.doc().inOrder()[0];
        QCOMPARE(QImage::fromData(b.assets().get(o->as<ImageData>()->asset)).convertToFormat(QImage::Format_ARGB32), i);
    }
    void pdfPagesAndRange() {
        Board b;
        QList<Page> pages;
        for (int i = 0; i < 8; ++i) pages << Page{300.0 + i * 10, 400, i == 6 ? 90 : 0, "P" + QByteArray::number(i + 1)};
        const QString f = b.file("a.pdf", samples::pdf(pages));
        b.import().addFiles({f}, {100, 200});
        QTRY_COMPARE(b.choice.count(), 1);
        QCOMPARE(b.choice[0][1].toInt(), 8);
        QCOMPARE(b.choice[0][2].toBool(), false);
        ContentBackend backend(static_cast<ContentImport&>(b.import()), *b.modules.services.settings);
        backend.addPdf(f, "1-3, 7", 8, {});
        QTRY_COMPARE(b.added.count(), 1);
        const auto all = b.doc().inOrder();
        QCOMPARE(all.size(), 4);
        const int expected[] = {0, 1, 2, 6};
        for (int i = 0; i < 4; ++i) {
            const auto* p = all[i]->as<PdfPageData>();
            QCOMPARE(p->page, expected[i]);
            const QSizeF s = QSizeF(300 + expected[i] * 10, 400) * 96 / 72;
            const QSizeF shown = i == 3 ? s.transposed() : s;       // the seventh lies on its side
            QVERIFY(std::abs(p->size.width() - shown.width()) < 0.01 && std::abs(p->size.height() - shown.height()) < 0.01);
            QCOMPARE(p->asset, all[0]->as<PdfPageData>()->asset);
            QCOMPARE(all[i]->origin.x(), 100.0);
            if (i) QVERIFY(std::abs(worldBounds(*all[i]).top() - worldBounds(*all[i - 1]).bottom() - Gap) < 0.01);
        }
        QCOMPARE(all[0]->origin.y(), 200.0);
        QCOMPARE(b.assets().get(all[0]->as<PdfPageData>()->asset), samples::pdf(pages));
        // The red square was at the top left; turned by 90 degrees it is at the top right.
        const QImage i = finalPicture(b.source(), *all[3], b.assets(), {512, 512});
        QVERIFY(i.width() > i.height());
        QCOMPARE(i.pixelColor(i.width() * 95 / 100, i.height() * 5 / 100), QColor(Qt::red));
        QCOMPARE(i.pixelColor(i.width() * 5 / 100, i.height() * 5 / 100), QColor(Qt::white));
        b.doc().undo();
        QCOMPARE(b.doc().count(), 0);
        QVERIFY(!b.doc().canUndo());
    }
    void pdfPassword() {
        Board b;
        const QByteArray original = samples::pdf({{300, 400, 0, "Secret"}, {300, 400}}, "open sesame");
        const QString f = b.file("locked.pdf", original);
        b.import().addFiles({f}, {});
        QTRY_COMPARE(b.choice.count(), 1);
        QCOMPARE(b.choice[0][2].toBool(), true);
        ContentBackend backend(static_cast<ContentImport&>(b.import()), *b.modules.services.settings);
        QSignalSpy yes(&backend, &ContentBackend::unlocked), no(&backend, &ContentBackend::unlockFailed);
        backend.unlock(f, "wrong");
        QTRY_COMPARE(no.count(), 1);
        backend.unlock(f, "open sesame");
        QTRY_COMPARE(yes.count(), 1);
        QCOMPARE(yes[0][1].toInt(), 2);
        b.import().addPdf(f, {0}, "wrong", {});
        QTRY_COMPARE(b.failed.count(), 1);
        b.import().addPdf(f, {0}, "open sesame", {});
        QTRY_COMPARE(b.added.count(), 1);
        const auto o = b.doc().inOrder()[0];
        const QByteArray stored = b.assets().get(o->as<PdfPageData>()->asset);
        QVERIFY(stored != original && !stored.contains("open sesame"));
        QCOMPARE(pdfInfo(stored, {}).result().problem, PdfProblem::None);
        const QImage i = finalPicture(b.source(), *o, b.assets(), {300, 400});
        QCOMPARE(i.pixelColor(10, 10), QColor(Qt::red));
        int dark = 0;
        for (int y = i.height() * 4 / 10; y < i.height() * 6 / 10; ++y) for (int x = 0; x < i.width(); ++x) dark += qGray(i.pixel(x, y)) < 100;
        QVERIFY(dark > 100);                               // the text could be decrypted
    }
    void pdfLimits() {
        Board b;
        const QString f = b.file("long.pdf", samples::pdf(QList<Page>(501)));
        b.import().addPdf(f, {}, {}, {});
        QTRY_COMPARE(b.failed.count(), 1);
        QVERIFY(b.failed[0][0].toString().contains(u"500"));
        QVector<int> most(500);
        std::iota(most.begin(), most.end(), 1);
        b.import().addPdf(f, most, {}, {});
        QTRY_COMPARE(b.added.count(), 1);
        QCOMPARE(b.doc().count(), 500);
        b.import().addPdf(f, {501}, {}, {});
        QTRY_COMPARE(b.failed.count(), 2);
    }
    void ranges() {
        const auto pages = [](const char* s, int n) { return parsePages(QString::fromUtf8(s), n).pages; };
        QCOMPARE(pages("1-3, 7", 10), QVector<int>({0, 1, 2, 6}));
        QCOMPARE(pages("", 3), QVector<int>({0, 1, 2}));
        QCOMPARE(pages(" 3 – 1 ;2,", 3), QVector<int>({2, 1, 0}));
        for (const char* bad : {"0", "11", "1-11", "a", "1--2", "-", ",", "1 2", "99999999999"}) {
            QVERIFY2(pages(bad, 10).isEmpty(), bad);
            QVERIFY(!parsePages(QString::fromUtf8(bad), 10).error.isEmpty());
        }
        QVERIFY(parsePages("", 501).error.contains(u"500"));
        QVERIFY(parsePages("1-501", 600).error.contains(u"500"));
        QCOMPARE(pages("101-600", 600).size(), 500);
    }
    void closingWhileImporting() {
        for (int wait : {0, 5, 30}) {
            Board b;
            QStringList files;
            for (int i = 0; i < 10; ++i) files << b.file(QString::number(i) + ".jpg", encoded(photo({1200, 900}, i), "JPG"));
            b.import().addFiles(files, {});
            QTest::qWait(wait);
            b.import().setContext(nullptr);
            QTest::qWait(100);
            QVERIFY(b.added.isEmpty() && b.doc().count() == 0);
        }
    }
};
WB_TEST_MAIN(T)
#include "test_import.moc"
