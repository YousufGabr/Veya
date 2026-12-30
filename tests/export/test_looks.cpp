// Every format of a board with everything on it, against BoardPainter.
#include "ExportKit.h"
using namespace exportkit;
class T : public QObject {
    Q_OBJECT
    Bench m;
private slots:
    void formats_data() {
        QTest::addColumn<bool>("dark");
        QTest::addColumn<bool>("pattern");
        QTest::newRow("light") << false << false;
        QTest::newRow("dark") << true << true;
    }
    void formats() {
        QFETCH(bool, dark);
        QFETCH(bool, pattern);
        const BoardSnapshot b = everything(m.assets, dark);
        const QString tag = QString::fromLatin1(QTest::currentDataTag());
        const auto check = [&](const QImage& actual, const QImage& expected, const char* what, double allowed, int tolerance) {
            const auto d = wbtest::compare(actual, expected, tolerance);
            qInfo("%s: %.3f %% differ, mean %.2f", what, d.changed * 100, d.mean);
            const QString base = keep(tag + u'-' + QString::fromLatin1(what));
            actual.save(base + QStringLiteral(".png"));
            d.picture.save(base + QStringLiteral("-difference.png"));
            return d.changed <= allowed;
        };
        const ExportPlan plan = m.services.exporter->plan(b, {ExportFormat::Png, {}, 2, pattern});
        const QImage reference = m.reference(b, plan.area, 2, pattern);
        reference.save(keep(tag + QStringLiteral("-reference.png")));

        const QString png = keep(tag + QStringLiteral("-export.png"));
        QCOMPARE(m.run(b, {ExportFormat::Png, png, 2, pattern}), QString());
        QVERIFY(check(QImage(png), reference, "png", 0.0002, 24));
        const QString jpg = keep(tag + QStringLiteral("-export.jpg"));
        QCOMPARE(m.run(b, {ExportFormat::Jpg, jpg, 2, pattern}), QString());
        QVERIFY(check(QImage(jpg), reference, "jpg", 0.02, 40));

        const QString pdf = keep(tag + QStringLiteral("-export.pdf"));
        QCOMPARE(m.run(b, {ExportFormat::Pdf, pdf, 2, pattern}), QString());
        const QByteArray data = read(pdf);
        const PdfFacts facts = readPdf(data);
        const QPointF shift((facts.size.width() - plan.area.width() * 0.75) / 2, (facts.size.height() - plan.area.height() * 0.75) / 2);
        QVERIFY(shift.x() >= 0 && shift.x() < 0.5 && shift.y() >= 0 && shift.y() < 0.5);
        QVERIFY(check(drawPdf(data, shift, 2 / 0.75, reference.size()), reference, "pdf", 0.01, 48));

        const QString eps = keep(tag + QStringLiteral("-export.eps"));
        QCOMPARE(m.run(b, {ExportFormat::Eps, eps, 2, pattern}), QString());
        const QImage printed = drawEps(eps, plan.area.size(), 2);
        if (printed.isNull()) qWarning("Ghostscript is missing, so the EPS file was not drawn");
        else QVERIFY(check(printed, reference, "eps", 0.015, 48));

        const QString svg = keep(tag + QStringLiteral("-export.svg"));
        QCOMPARE(m.run(b, {ExportFormat::Svg, svg, 2, pattern}), QString());
        const QImage seen = drawSvg(svg, plan.area.size(), 2);
        if (seen.isNull()) QSKIP("Microsoft Edge is missing, so the SVG file was not drawn");
        QVERIFY(check(seen.copy(reference.rect()), reference, "svg", 0.015, 48));
    }
    void pdfAt800() {
        const BoardSnapshot b = everything(m.assets);
        const QString path = m.file("a.pdf");
        QCOMPARE(m.run(b, {ExportFormat::Pdf, path, 1, false}), QString());
        const QByteArray data = read(path);
        const QRectF area = m.services.exporter->plan(b, {}).area;
        const QSizeF size = readPdf(data).size;
        const QPointF shift((size.width() - area.width() * 0.75) / 2, (size.height() - area.height() * 0.75) / 2);
        double sum = 0, worst = 0;
        int n = 0;
        for (double y = 0; y < area.height(); y += 200) for (double x = 0; x < area.width(); x += 200, ++n) {
            const QRectF part = QRectF(x, y, 200, 200) & QRectF(QPointF(), area.size());
            const QImage expected = m.reference(b, part.translated(area.topLeft()), 8);
            const QImage actual = drawPdf(data, shift + part.topLeft() * 0.75, 8 / 0.75, expected.size());
            const auto d = wbtest::compare(actual, expected, 48);
            sum += d.changed;
            if (d.changed > worst) { worst = d.changed; actual.save(keep(QStringLiteral("pdf800-worst.png"))); d.picture.save(keep(QStringLiteral("pdf800-worst-difference.png"))); }
        }
        qInfo("800 %%: %.3f %% differ, worst tile %.3f %%", sum / n * 100, worst * 100);
        QVERIFY(sum / n < 0.003 && worst < 0.015);
    }
};
WB_TEST_MAIN(T)
#include "test_looks.moc"
