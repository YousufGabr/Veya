// What is inside exported PDF files.
#include "ExportKit.h"
#include <QElapsedTimer>
using namespace exportkit;

// One page of 300 x 200 points with the word "Corner" at the top left, optionally turned or cropped by the file itself.
static QByteArray pagePdf(int rotate, const QByteArray& crop) {
    QByteArray d = wbtest::samplePdf();
    d.replace("/MediaBox[0 0 595 842]", "/MediaBox[0 0 595 842]" + (crop.isEmpty() ? QByteArray() : "/CropBox[" + crop + "]") + (rotate ? "/Rotate " + QByteArray::number(rotate) : QByteArray()));
    return d.left(d.indexOf("xref\n")) + "trailer<</Size 6/Root 1 0 R>>\n%%EOF\n";       // PDFium rebuilds the table
}

class T : public QObject {
    Q_OBJECT
    Bench m;
    QByteArray pdf(const BoardSnapshot& b, bool pattern = false) {
        const QString path = m.file("out.pdf");
        const QString error = m.run(b, {ExportFormat::Pdf, path, 1, pattern});
        if (!error.isEmpty()) qWarning().noquote() << error;
        return read(path);
    }
private slots:
    void picturesAndText() {
        BoardSnapshot b = everything(m.assets);
        QByteArray d = pdf(b, true);
        PdfFacts f = readPdf(d);
        QCOMPARE(f.pages, 1);
        QCOMPARE(f.images, 2);                               // exactly the two the user added, at full resolution
        QVERIFY(f.imageSizes.contains(QSize(200, 140)) && f.imageSizes.contains(QSize(320, 200)));
        qInfo() << f.text << f.forms << "forms," << d.size() << "bytes";
        for (const char* s : {"Plain words", "bold", "italic", "text that wraps", "A sticky note", "Searchable words", "Sample 1", "inside"})
            QVERIFY2(findInPdf(d, QString::fromLatin1(s)) > 0, s);
        QVERIFY(f.text.contains(QStringLiteral("abc")));
        QVERIFY(!f.text.contains(QChar(0xfffd)));
        // Selecting marks the place where the words are drawn.
        QVector<QRectF> boxes;
        QVERIFY(selectInPdf(d, QStringLiteral("Searchable"), &boxes));
        QRectF all;
        for (const auto& r : std::as_const(boxes)) all |= r;
        const QRectF area = m.services.exporter->plan(b, {}).area;
        const QRectF textBox((QPointF(790, 430) - area.topLeft()) * 0.75, QSizeF(220, 60) * 0.75);
        QVERIFY(textBox.adjusted(-1, -1, 1, 1).contains(all) && all.width() > 60);

        b.objects.removeIf([](const ObjectPtr& o) { return o->type() == ObjectType::Image; });
        QCOMPARE(readPdf(pdf(b, true)).images, 0);
        b.objects.removeIf([](const ObjectPtr& o) { return o->type() == ObjectType::PdfPage || exporting::isHighlighter(*o); });
        d = pdf(b);                                          // Qt's file directly
        QCOMPARE(readPdf(d).images, 0);
        QCOMPARE(readPdf(d).forms, 0);
        QVERIFY(findInPdf(d, QStringLiteral("Searchable words")) > 0);
    }
    void arabic() {
        BoardSnapshot b;
        const QString words = QStringLiteral("\u0645\u0631\u062d\u0628\u0627");
        b.objects = {put(text({0, 0}, 300, {{words, QStringLiteral("Segoe UI"), 40, false, false, false, 0xff000000}}))};
        const auto f = readPdf(pdf(b));
        qInfo() << f.text << findInPdf(read(m.file("out.pdf")), words);
        // Readers see either the letters or their joined forms, which stand for the same letters.
        const QString plain = f.text.normalized(QString::NormalizationForm_KC).simplified();
        QString back = words;
        std::reverse(back.begin(), back.end());
        QVERIFY2(plain == words || plain == back, qPrintable(plain));
    }
    void everyEmojiIsVector() {
        BoardSnapshot b;
        auto codes = m.content.codes();
        codes.sort();
        QCOMPARE(codes.size(), 1595);
        for (qsizetype i = 0; i < codes.size(); ++i) b.objects << put(wbtest::emoji(QPointF(i % 40, i / 40) * 64, codes[i]));
        const QByteArray d = pdf(b);
        const auto f = readPdf(d);
        // And each looks as it should, including those whose transparent groups were rebuilt.
        const QRectF area = m.services.exporter->plan(b, {}).area;
        const QPointF shift((f.size.width() - area.width() * 0.75) / 2, (f.size.height() - area.height() * 0.75) / 2);
        const QRectF whole(area.toAlignedRect());
        QCOMPARE(whole, area);                               // so that all pictures have the same pixels
        const QImage expected = m.reference(b, whole, 2), actual = drawPdf(d, shift + (whole.topLeft() - area.topLeft()) * 0.75, 2 / 0.75, expected.size());
        for (qsizetype i = 0; i < codes.size(); ++i) {
            const QRect r(((b.objects[i]->origin - whole.topLeft()) * 2 - QPointF(64, 64)).toPoint(), QSize(128, 128));
            const auto diff = wbtest::compare(actual.copy(r), expected.copy(r), 64);
            QVERIFY2(diff.changed < 0.03, qPrintable(codes[i] + u' ' + QString::number(diff.changed)));
        }
        const QString svg = m.file("emoji.svg");
        QCOMPARE(m.run(b, {ExportFormat::Svg, svg, 1, false}), QString());
        const QImage seen = drawSvg(svg, area.size(), 2);
        if (seen.isNull()) qWarning() << "Microsoft Edge is missing, so the SVG file was not drawn";
        else for (qsizetype i = 0; i < codes.size(); ++i) {
            const QRect r(((b.objects[i]->origin - whole.topLeft()) * 2 - QPointF(64, 64)).toPoint(), QSize(128, 128));
            const QPoint moved = ((area.topLeft() - whole.topLeft()) * 2).toPoint();
            const auto diff = wbtest::compare(seen.copy(r.translated(-moved)), expected.copy(r), 64);
            QVERIFY2(diff.changed < 0.03, qPrintable(QStringLiteral("SVG ") + codes[i] + u' ' + QString::number(diff.changed)));
        }
        if (f.images) for (const auto& c : codes) {
            BoardSnapshot one;
            one.objects = {put(wbtest::emoji({0, 0}, c))};
            if (readPdf(pdf(one)).images) qWarning() << "contains a picture:" << c;
        }
        QCOMPARE(f.images, 0);
    }
    void typedEmoji() {
        BoardSnapshot b;
        const QString s = QStringLiteral("a \U0001F468\u200D\U0001F4BB b \u2764\uFE0F c \U0001F44D\U0001F3FD d 1\uFE0F\u20E3 e \U0001F1E9\U0001F1EA \u00a9 end");
        b.objects = {put(text({0, 0}, 700, {{s, QStringLiteral("Segoe UI"), 40, false, false, false, 0xff202020}}))};
        const auto table = exporting::findTextEmoji(b.objects, m.content);
        QCOMPARE(table.value(QStringLiteral("\U0001F468\u200D\U0001F4BB")), QStringLiteral("1f468-200d-1f4bb"));
        QCOMPARE(table.value(QStringLiteral("\u2764\uFE0F")), QStringLiteral("2764-fe0f"));
        QCOMPARE(table.value(QStringLiteral("\U0001F44D\U0001F3FD")), QStringLiteral("1f44d"));
        const QByteArray d = pdf(b);
        const auto f = readPdf(d);
        drawPdf(d, {}, 2, (f.size * 2).toSize()).save(keep(QStringLiteral("typed-emoji-pdf.png")));
        m.reference(b, m.services.exporter->plan(b, {}).area, 1.5).save(keep(QStringLiteral("typed-emoji-reference.png")));
        QCOMPARE(f.images, 0);
        QVERIFY(findInPdf(d, QStringLiteral("end")) == 1);
    }
    void originalPages_data() {
        QTest::addColumn<int>("rotate");
        QTest::addColumn<QByteArray>("crop");
        for (int r : {0, 90, 180, 270}) QTest::addRow("%d", r) << r << QByteArray();
        QTest::newRow("cropped") << 0 << QByteArray("50 550 400 700");
        QTest::newRow("cropped 90") << 90 << QByteArray("50 550 400 700");
    }
    void originalPages() {
        QFETCH(int, rotate);
        QFETCH(QByteArray, crop);
        BoardSnapshot b;
        QSizeF size = crop.isEmpty() ? QSizeF(595, 842) : QSizeF(350, 150);
        if (rotate % 180) size.transpose();
        const auto h = m.assets.put(pagePdf(rotate, crop), QStringLiteral("application/pdf"));
        for (const double angle : {0.0, 30.0}) {
            Object o;
            o.origin = {angle * 40, 0};
            o.data = PdfPageData{h, 0, size};
            o.rotation = angle;
            b.objects << makeObject(o);
        }
        const QByteArray d = pdf(b);
        const QRectF area = m.services.exporter->plan(b, {}).area;
        const PdfFacts f = readPdf(d);
        QCOMPARE(f.images, 0);
        QCOMPARE(findInPdf(d, QStringLiteral("Sample")), 2);
        const QImage expected = m.reference(b, area, 1.5);
        const QPointF shift((f.size.width() - area.width() * 0.75) / 2, (f.size.height() - area.height() * 0.75) / 2);
        const QImage actual = drawPdf(d, shift, 2, expected.size());
        const auto diff = wbtest::compare(actual, expected, 64);
        if (diff.changed > 0.005) { actual.save(keep(QStringLiteral("page-actual.png"))); expected.save(keep(QStringLiteral("page-expected.png"))); }
        QVERIFY2(diff.changed <= 0.005, qPrintable(QString::number(diff.changed)));
    }
    void fieldsAndComments() {
        const QByteArray original = formPdf();
        BoardSnapshot b;
        Object o;
        o.data = PdfPageData{m.assets.put(original, QStringLiteral("application/pdf")), 0, {400, 800 / 3.0}};   // natural size
        b.objects = {makeObject(o)};
        const QByteArray d = pdf(b);
        QCOMPARE(m.assets.get(o.as<PdfPageData>()->asset), original);
        const QRectF area = m.services.exporter->plan(b, {}).area;
        const PdfFacts f = readPdf(d);
        const QPointF shift((f.size.width() - area.width() * 0.75) / 2, (f.size.height() - area.height() * 0.75) / 2);
        const QPointF page = (worldBounds(*b.objects[0]).topLeft() - area.topLeft()) * 0.75;
        const QImage actual = drawPdf(d, shift + page, 2, {600, 400}), expected = canvasView(original);
        actual.save(keep(QStringLiteral("fields-export.png")));
        expected.save(keep(QStringLiteral("fields-canvas.png")));
        QCOMPARE(actual.pixelColor(480, 60), QColor(230, 26, 26));      // comment
        QCOMPARE(actual.pixelColor(320, 200), expected.pixelColor(320, 200));   // ticked box
        QVERIFY(actual.pixelColor(320, 200) != QColor(Qt::white));
        QCOMPARE(actual.pixelColor(480, 320), QColor(Qt::white));       // hidden comment
        QCOMPARE(f.images, 0);
        qInfo() << f.text;
        for (const char* s : {"Original words", "Prepared", "Unprepared"}) QVERIFY2(findInPdf(d, QString::fromLatin1(s)) > 0, s);
        const auto diff = wbtest::compare(actual, expected, 48);
        QVERIFY2(diff.changed < 0.005, qPrintable(QString::number(diff.changed)));
    }
    void damagedPageFallsBack() {
        BoardSnapshot b;
        Object o;
        o.data = PdfPageData{m.assets.put("no pdf", QStringLiteral("application/pdf")), 0, {200, 100}};
        b.objects = {makeObject(o), put(wbtest::stroke({-50, 0}, {50, 0}))};
        QCOMPARE(readPdf(pdf(b)).pages, 1);
    }
    void orderOfLayers() {
        // Marker below ink, ink below page, marker on the page: every overlap must stay in order.
        BoardSnapshot b;
        QRandomGenerator r(7);
        for (int i = 0; i < 300; ++i) {
            const QPointF p(r.bounded(900), r.bounded(600)), q(r.bounded(-120, 120), r.bounded(-120, 120));
            const bool marker = r.bounded(2);
            const QRgb c = marker ? QRgb(0xff000000 | (0x808080 + (r.generate() & 0x7f7f7f))) : QRgb(0xff000000 | (r.generate() & 0xffffff));
            b.objects << put(wbtest::stroke(p, p + q, marker ? Texture::Highlighter : Texture::Pen, marker ? 30.f : 8.f, c));
        }
        const QByteArray d = pdf(b);
        const PdfFacts f = readPdf(d);
        const QRectF area = m.services.exporter->plan(b, {}).area;
        const QImage expected = m.reference(b, area, 1.5);
        const QPointF shift((f.size.width() - area.width() * 0.75) / 2, (f.size.height() - area.height() * 0.75) / 2);
        const auto diff = wbtest::compare(drawPdf(d, shift, 2, expected.size()), expected, 64);
        qInfo() << f.forms << "layers," << diff.changed * 100 << "% differ";
        QVERIFY(diff.changed < 0.01);
    }
    void pencilBudget() {
        BoardSnapshot b;
        for (int i = 0; i < 400; ++i) b.objects << put(wbtest::stroke({0, i * 60.0}, {1500, i * 60.0 + 20}, Texture::Pencil, 40));
        const exporting::BoardPainter p(m.services, m.assets, b, 0.02);
        qint64 allowed = 0;
        for (const auto& o : b.objects) allowed += p.grainPoints(*o);
        QVERIFY(allowed <= exporting::GrainPoints && allowed > exporting::GrainPoints / 2);
        b.objects << put(wbtest::stroke({0, -100}, {3, -100}, Texture::Pencil, 3));
        QVERIFY(exporting::BoardPainter(m.services, m.assets, b, 0.02).grainPoints(*b.objects.last()) >= 200);
        QCOMPARE(readPdf(pdf(b)).images, 0);
    }
    void speed() {
        const BoardSnapshot b = wbtest::handwriting(10000);
        QElapsedTimer t;
        t.start();
        const QByteArray d = pdf(b);
        qInfo() << "10,000 strokes:" << t.elapsed() << "ms," << d.size() / 1024 << "KB";
        QCOMPARE(readPdf(d).pages, 1);
#if defined(NDEBUG) && !defined(QT_DEBUG)
        QVERIFY(t.elapsed() < 10000);
#endif
        BoardSnapshot mixed = b;                             // every tenth is a marker: many layers would be slow
        for (qsizetype i = 0; i < mixed.objects.size(); i += 10) {
            Object o = *mixed.objects[i];
            auto s = *o.as<StrokeData>();
            s.texture = Texture::Highlighter; s.color = 0xffffe600; s.thickness = 20;
            o.data = s;
            mixed.objects[i] = makeObject(o);
        }
        t.start();
        const QByteArray e = pdf(mixed);
        qInfo() << "with markers:" << t.elapsed() << "ms," << e.size() / 1024 << "KB," << readPdf(e).forms << "layers";
    }
};
WB_TEST_MAIN(T)
#include "test_pdf.moc"
