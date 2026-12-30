// Background, sizes, cancelling, blocked files, progress, and what an SVG file may contain.
#include "PictureData.h"
#include <QBuffer>
#include <QColorSpace>
#include <QRandomGenerator>
#include <QtEndian>
#include "ExportKit.h"
#include "SvgCleaner.h"
#include <QElapsedTimer>
#include <QImageReader>
#include <QXmlStreamReader>
#include <windows.h>
#undef near
#undef far
using namespace exportkit;
static const ExportFormat all[]{ExportFormat::Png, ExportFormat::Jpg, ExportFormat::Svg, ExportFormat::Pdf, ExportFormat::Eps};
static const char* const names[]{"a.png", "a.jpg", "a.svg", "a.pdf", "a.eps"};

class T : public QObject {
    Q_OBJECT
    Bench m;
    QStringList folder() const { return QDir(m.dir.path()).entryList(QDir::Files | QDir::Hidden); }
    // Any of the formats as a picture with 1 pixel per unit.
    QImage look(const QString& path, ExportFormat f, QSizeF area) {
        if (f == ExportFormat::Svg) return drawSvg(path, area, 1);
        if (f == ExportFormat::Eps) return drawEps(path, area, 1);
        if (f == ExportFormat::Pdf) {
            const QByteArray d = read(path);
            const QSizeF page = readPdf(d).size;
            return drawPdf(d, QPointF(page.width() - area.width() * 0.75, page.height() - area.height() * 0.75) / 2, 1 / 0.75, area.toSize());
        }
        return QImage(path);
    }
private slots:
    void cleanup() { for (const auto& f : folder()) QFile::remove(m.dir.filePath(f)); }

    void backgroundAndPattern_data() {
        QTest::addColumn<int>("format");
        QTest::addColumn<int>("pattern");
        for (int f = 0; f < 5; ++f) for (int p = 0; p < 4; ++p) QTest::addRow("%s %d", names[f], p) << f << p;
    }
    void backgroundAndPattern() {
        QFETCH(int, format);
        QFETCH(int, pattern);
        BoardSnapshot b;
        b.style = {0xff305070, Pattern(pattern), 40};
        b.objects = {put(wbtest::stroke({110, 100}, {130, 100}))};
        const QString path = m.file(names[format]);
        const QRectF area = m.services.exporter->plan(b, {}).area;
        for (const bool chosen : {false, true}) {
            QCOMPARE(m.run(b, {all[format], path, 1, chosen}), QString());
            const QImage i = look(path, all[format], area.size());
            if (i.isNull()) QSKIP("The program that draws this format is missing");
            const auto at = [&](double x, double y) { return i.pixelColor((QPointF(x, y) - area.topLeft()).toPoint()); };
            // Brightest value near a point of the pattern, compared with the plain background.
            const auto marked = [&](double x, double y) {
                int best = 0;
                for (int k = -1; k <= 1; ++k) for (int l = -1; l <= 1; ++l) best = std::max(best, at(x + k, y + l).red());
                return best > 0x30 + 15;
            };
            const QColor plain = at(100, 100);
            QVERIFY(std::abs(plain.red() - 0x30) < 4 && std::abs(plain.green() - 0x50) < 4 && std::abs(plain.blue() - 0x70) < 4);
            QCOMPARE(marked(120, 80), chosen && pattern != 0);                 // dots, grid and lines meet here
            QCOMPARE(marked(100, 80), chosen && pattern >= 2);                 // on a horizontal line
            QCOMPARE(marked(120, 60 + 1), chosen && pattern == 2);             // on a vertical line
        }
    }
    void patternOpacity() {
        BoardSnapshot b;
        b.objects = {put(wbtest::stroke({110, 100}, {130, 100}))};
        const QRectF area = m.services.exporter->plan(b, {}).area;
        for (const float opacity : {0.f, 0.05f, 0.5f, 1.f}) {
            b.style = {0xffffffff, Pattern::Lines, 40, opacity};
            for (int f = 0; f < 5; ++f) {
                const QString path = m.file(names[f]);
                QCOMPARE(m.run(b, {all[f], path, 4, true}), QString());
                const QImage i = f < 2 ? QImage(path) : f == 2 ? drawSvg(path, area.size(), 4) : f == 4 ? drawEps(path, area.size(), 4)
                    : drawPdf(read(path), {}, 4 / 0.75, (area.size() * 4).toSize());
                if (i.isNull()) continue;
                int darkest = 255;
                for (int y = -6; y <= 6; ++y) darkest = std::min(darkest, i.pixelColor(((QPointF(100, 80) - area.topLeft()) * 4).toPoint() + QPoint(0, y)).red());
                const double wanted = 255 * (1 - (opacity > 0 ? opacity : 40 / 255.0));
                QVERIFY2(std::abs(darkest - wanted) < 9, qPrintable(QStringLiteral("%1 %2: %3").arg(QLatin1StringView(names[f])).arg(opacity).arg(darkest)));
            }
        }
    }
    void epsIsVector() {
        const QString path = m.file("a.eps");
        const auto pictures = [&](const BoardSnapshot& b, bool pattern = false) {
            const QString error = m.run(b, {ExportFormat::Eps, path, 1, pattern});
            if (!error.isEmpty()) { qWarning().noquote() << error; return -1; }
            const QByteArray d = read(path);
            for (const auto& line : d.split('\n')) if (line.size() > 255) return -2;
            if (std::any_of(d.begin(), d.end(), [](char c) { return uchar(c) > 126; })) return -3;
            return int(d.count(" I\n") + d.count(" J\n"));
        };
        const auto marker = [](double y, QRgb c) { return put(wbtest::stroke({-150, y}, {150, 200}, Texture::Highlighter, 30, c)); };
        BoardSnapshot b;
        b.title = QStringLiteral("Brackets ) and \\");
        b.objects = {put(wbtest::note({0, 0}, QStringLiteral("note"))), put(wbtest::emoji({300, 0})),
                     put(text({0, 200}, 300, {{QStringLiteral("Words \U0001F600"), {}, 30, false, true, true, 0xff000000}}))};
        QCOMPARE(pictures(b), 0);
        QVERIFY(read(path).startsWith("%!PS-Adobe-3.0 EPSF-3.0\n%%BoundingBox: 0 0 "));
        QVERIFY(read(path).contains("%%Title: (Brackets \\) and \\\\)\n"));
        for (int k = 0; k < 40; ++k) b.objects << marker(190 + k / 4.0, 0xffffe600);
        QCOMPARE(pictures(b), 0);              // one color many times costs next to nothing
        QVERIFY(read(path).size() < 5'000'000);
        for (int k = 0; k < 14; ++k) b.objects << marker(190 + k, qRgb(120 + k * 9, 110 + k * 7, k * 6));
        const int given = pictures(b);         // many colors on top of each other would repeat too much
        QVERIFY2(given > 0 && given < 14 && read(path).size() < 60'000'000, qPrintable(QStringLiteral("%1 pictures, %2 bytes").arg(given).arg(read(path).size())));
        const QRectF area = m.services.exporter->plan(b, {}).area;
        if (const QImage i = drawEps(path, area.size(), 1); !i.isNull()) QVERIFY(wbtest::compare(i, m.reference(b, area, 1), 64).changed < 0.02);

        b.objects = {put(wbtest::stroke({-100, 106}, {100, 106})), put(wbtest::note({0, 0}, QStringLiteral("note")), 0)};
        QCOMPARE(pictures(b), 1);              // a shadow over a line
        b.objects = {put(wbtest::stroke({-50, 0}, {50, 0})), put(wbtest::note({0, 0}, QStringLiteral("note")), 0)};
        QCOMPARE(pictures(b), 0);              // the line is completely covered
        b.style.pattern = Pattern::Grid;
        QCOMPARE(pictures(b, true), 1);
        b.title = QStringLiteral("\u0645\u0631\u062d\u0628\u0627");
        QCOMPARE(pictures(b), 0);
        QVERIFY(!read(path).contains("%%Title"));
    }
    void epsEmojis() {
        BoardSnapshot b;
        auto codes = m.content.codes();
        codes.sort();
        for (qsizetype i = 0; i < codes.size(); ++i) b.objects << put(wbtest::emoji(QPointF(i % 40, i / 40) * 64, codes[i]));
        const QString path = m.file("a.eps");
        QCOMPARE(m.run(b, {ExportFormat::Eps, path, 1, false}), QString());
        qInfo() << read(path).count(" I\n") << "of" << codes.size() << "are pictures," << read(path).size() << "bytes";
        QVERIFY(read(path).count(" I\n") < 60);
        const QRectF area = m.services.exporter->plan(b, {}).area;
        const QImage seen = drawEps(path, area.size(), 1), expected = m.reference(b, area, 1);
        if (seen.isNull()) QSKIP("Ghostscript is missing");
        for (qsizetype i = 0; i < codes.size(); ++i) {
            const QRect r((b.objects[i]->origin - area.topLeft() - QPointF(32, 32)).toPoint(), QSize(64, 64));
            const auto d = wbtest::compare(seen.copy(r), expected.copy(r), 90);
            QVERIFY2(d.changed < 0.08, qPrintable(QStringLiteral("%1: %2").arg(codes[i]).arg(d.changed)));
        }
    }
    void highlighterIsReadable_data() {
        QTest::addColumn<int>("format");
        QTest::addColumn<bool>("dark");
        for (int f = 0; f < 5; ++f) for (const bool d : {false, true}) QTest::addRow("%s %s", names[f], d ? "dark" : "light") << f << d;
    }
    void highlighterIsReadable() {
        QFETCH(int, format);
        QFETCH(bool, dark);
        BoardSnapshot b;
        b.style.background = dark ? 0xff101010 : 0xffffffff;
        const QRgb marker = 0xffffe600;                    // the usual yellow; on dark boards it is toned down
        b.objects = {put(text({0, 0}, 300, {{QStringLiteral("HHHHHHHH"), QStringLiteral("Segoe UI"), 40, true, false, false, dark ? 0xffffffff : 0xff000000}})),
                     put(wbtest::stroke({-140, -20}, {60, -20}, Texture::Highlighter, 60, marker)), put(wbtest::stroke({-140, -15}, {60, -15}, Texture::Highlighter, 60, marker))};
        const QString path = m.file(names[format]);
        const QSizeF area = m.services.exporter->plan(b, {}).area.size();
        QCOMPARE(m.run(b, {all[format], path, 1, false}), QString());
        const QImage i = look(path, all[format], area);
        if (i.isNull()) QSKIP("The program that draws this format is missing");
        int words = 0, color = 0, other = 0;
        const QColor c(highlighterOn(marker, dark));
        for (int y = 0; y < i.height(); ++y) for (int x = 0; x < i.width() / 2; ++x) {
            const QColor p = i.pixelColor(x, y);
            const auto near = [&](const QColor& q) { return std::abs(p.red() - q.red()) < 24 && std::abs(p.green() - q.green()) < 24 && std::abs(p.blue() - q.blue()) < 24; };
            if (near(dark ? Qt::white : Qt::black)) ++words; else if (near(c)) ++color; else if (!near(QColor(b.style.background))) ++other;
        }
        QVERIFY2(words > 800 && color > 3000 && other < words, qPrintable(QStringLiteral("%1 %2 %3").arg(words).arg(color).arg(other)));
    }
    void noteShadow() {
        BoardSnapshot b;
        b.objects = {put(wbtest::note({0, 0}, QStringLiteral("note")), 0)};
        QRectF area = m.services.exporter->plan(b, {}).area;
        QCOMPARE(area, QRectF(-107.75, -104.75, 215.5, 215.5).adjusted(-48, -48, 48, 48));
        for (int f = 0; f < 5; ++f) {
            const QString path = m.file(names[f]);
            QCOMPARE(m.run(b, {all[f], path, 1, false}), QString());
            const QImage i = look(path, all[f], area.size());
            if (i.isNull()) QSKIP("The program that draws this format is missing");
            i.save(keep(QStringLiteral("shadow-%1.png").arg(f)));
            const auto grey = [&](double x, double y) { return i.pixelColor((QPointF(x, y) - area.topLeft()).toPoint()).red(); };
            // Below the paper: nearly 22 % right at its edge, half of it 4 units further, nothing outside. Above: much less.
            QVERIFY2(std::abs(grey(0, 101.5) - 199) < 9, qPrintable(QString::number(grey(0, 101.5))));
            QVERIFY2(std::abs(grey(0, 107) - 227) < 12, qPrintable(QString::number(grey(0, 107))));
            QVERIFY(grey(0, 114) >= 253);
            QVERIFY(grey(0, -103) > grey(0, 101.5) + 15);
            QVERIFY(grey(0, -109) >= 253);
        }
        QVERIFY(findInPdf(read(m.file("a.pdf")), QStringLiteral("note")) == 1);
        QCOMPARE(readPdf(read(m.file("a.pdf"))).images, 0);
        QVERIFY(read(m.file("a.svg")).contains(">note</tspan>"));
    }
    void largeBoards() {
        BoardSnapshot b;
        for (int i = 0; i < 50; ++i) b.objects << put(wbtest::stroke({i * 2000.0, 0}, {i * 2000.0 + 1500, 30000}, Texture::Pen, 60));
        for (const auto f : {ExportFormat::Png, ExportFormat::Jpg, ExportFormat::Pdf, ExportFormat::Eps}) {
            const ExportOptions o{f, m.file(names[int(f)]), 4, false};
            const ExportPlan p = m.services.exporter->plan(b, o);
            QVERIFY(p.reduced && !p.note.isEmpty());
            QCOMPARE(m.run(b, o), QString());
            if (f == ExportFormat::Eps) {
                const auto box = read(o.path).left(200).split('\n').at(1).split(' ');
                QCOMPARE(std::max(box.at(3).toInt(), box.at(4).toInt()), 14400);
            } else if (f == ExportFormat::Pdf) {
                const auto facts = readPdf(read(o.path));
                QVERIFY(std::max(facts.size.width(), facts.size.height()) <= 14400);
                QVERIFY(std::max(facts.size.width(), facts.size.height()) > 14390);
            } else {
                QVERIFY(p.pixels.width() <= 16384 && p.pixels.height() <= 16384 && double(p.pixels.width()) * p.pixels.height() <= 1e8);
                QImageReader::setAllocationLimit(0);
                QCOMPARE(QImageReader(o.path).size(), p.pixels);
                QVERIFY(p.note.contains(QString::number(p.pixels.width())));
            }
        }
        BoardSnapshot square;                              // the limit of 100 megapixels, reached by a square
        square.objects = {put(wbtest::shape(ShapeKind::Polygon, {0, 0}, {6000, 6000}, 20))};
        const ExportPlan p = m.services.exporter->plan(square, {ExportFormat::Png, {}, 4, false});
        QVERIFY(p.reduced && double(p.pixels.width()) * p.pixels.height() <= 1e8 && p.pixels.width() > 9990);
        QVERIFY(!m.services.exporter->plan(square, {ExportFormat::Pdf, {}, 4, false}).reduced);
    }
    void farAway() {                                       // positions beyond the precision of float
        BoardSnapshot near, far;
        near.objects = {put(wbtest::shape(ShapeKind::Ellipse, {0, 0}, {100, 60})), put(text({0, 0}, 100, {{QStringLiteral("far"), {}, 30, false, false, false, 0xff000000}}))};
        for (const auto& o : near.objects) far.objects << moved(o, {1e7, -1e7});
        for (int f = 0; f < 5; ++f) {
            const QString p = m.file(names[f]);
            QCOMPARE(m.run(near, {all[f], p, 2, false}), QString());
            const QSizeF area = m.services.exporter->plan(near, {}).area.size();
            const QImage a = look(p, all[f], area);
            QCOMPARE(m.run(far, {all[f], p, 2, false}), QString());
            if (!a.isNull()) QVERIFY(wbtest::compare(look(p, all[f], area), a, 40).changed < 0.001);
        }
    }
    void cancelling() {
        BoardSnapshot b = wbtest::handwriting(3000);
        const BoardSnapshot more = everything(m.assets);
        b.objects += more.objects;
        auto& e = *m.services.exporter;
        QRandomGenerator r(3);
        int stopped = 0;
        qint64 slowest[5] = {};
        for (int n = 0; n < 60; ++n) {
            const int f = n % 5;
            const QString path = m.file(names[f]);
            const bool existing = r.bounded(2);
            if (existing) { QFile q(path); QVERIFY(q.open(QIODevice::WriteOnly)); q.write("old"); }
            QSignalSpy done(&e, &IExporter::finished), failed(&e, &IExporter::failed);
            e.start(b, m.assets, {all[f], path, 1, true});
            QVERIFY(e.busy());
            QTest::qWait(int(r.bounded(f == 2 ? 200 : 700)));
            QElapsedTimer t;
            t.start();
            e.cancel();
            const qint64 took = t.elapsed();
            slowest[f] = std::max(slowest[f], took);
            QVERIFY2(took < 3000, qPrintable(QStringLiteral("%1: %2 ms").arg(QLatin1StringView(names[f])).arg(took)));
            QVERIFY(!e.busy() && failed.isEmpty());
            if (done.isEmpty()) {
                ++stopped;
                QCOMPARE(folder(), existing ? QStringList{QString::fromLatin1(names[f])} : QStringList());
                if (existing) QCOMPARE(read(path), QByteArray("old"));
                QTest::qWait(1);
                QVERIFY(done.isEmpty());                   // nothing arrives later
            } else QCOMPARE(folder().size(), 1);
            QFile::remove(path);
        }
        qInfo() << stopped << "of 60 stopped before the end, after at most" << slowest[0] << slowest[1] << slowest[2] << slowest[3] << slowest[4] << "ms";
        QVERIFY(stopped > 20);
    }
    void blockedFiles() {
        BoardSnapshot b;
        b.objects = {put(wbtest::stroke({0, 0}, {50, 0}))};
        for (int f = 0; f < 5; ++f) {
            const QString path = m.file(names[f]);
            { QFile q(path); QVERIFY(q.open(QIODevice::WriteOnly)); q.write("old"); }
            for (const DWORD share : {DWORD(FILE_SHARE_READ), DWORD(0), DWORD(FILE_SHARE_READ | FILE_SHARE_WRITE)}) {
                const HANDLE h = CreateFileW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(path).utf16()), GENERIC_READ, share, nullptr, OPEN_EXISTING, 0, nullptr);
                QVERIFY(h != INVALID_HANDLE_VALUE);
                const QString error = m.run(b, {all[f], path, 1, false});
                CloseHandle(h);
                QVERIFY2(error.contains(QStringLiteral("open in another program")), qPrintable(error));
                QCOMPARE(read(path), QByteArray("old"));
                QCOMPARE(folder().size(), 1);
            }
            QFile(path).setPermissions(QFile::ReadOwner | QFile::ReadUser);
            QVERIFY(m.run(b, {all[f], path, 1, false}).contains(QStringLiteral("write-protected")));
            QFile(path).setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser);
            QCOMPARE(m.run(b, {all[f], path, 1, false}), QString());
            QVERIFY(read(path).size() > 100);
            QFile::remove(path);
        }
        QVERIFY(!m.run(b, {ExportFormat::Pdf, m.dir.filePath(QStringLiteral("missing/a.pdf")), 1, false}).isEmpty());
        QVERIFY(!m.run(b, {ExportFormat::Pdf, m.dir.path(), 1, false}).isEmpty());
        QVERIFY(!m.run({}, {ExportFormat::Pdf, m.file("a.pdf"), 1, false}).isEmpty());
        QVERIFY(folder().isEmpty());
    }
    void progress() {
        BoardSnapshot b = wbtest::handwriting(6000);
        b.objects << put(wbtest::stroke({0, 0}, {900, 900}, Texture::Highlighter, 40, 0xffffe600));
        auto& e = *m.services.exporter;
        for (int f = 0; f < 5; ++f) {
            QElapsedTimer t;
            qint64 last = 0, longest = 0;
            double value = 0;
            bool rising = true;
            const auto c = connect(&e, &IExporter::progress, this, [&](double v) { longest = std::max(longest, t.elapsed() - last); last = t.elapsed(); rising = rising && v >= value && v <= 1; value = v; });
            t.start();
            QCOMPARE(m.run(b, {all[f], m.file(names[f]), 4, false}), QString());
            disconnect(c);
            qInfo() << names[f] << t.elapsed() << "ms, longest pause" << longest << "ms";
            QVERIFY(rising && value == 1);
            QVERIFY(longest <= 200);
        }
    }
    void userMayGoOnDrawing() {                            // the export holds its own state of the board
        AssetMap a;
        const auto s = m.board(wbtest::handwriting(500), a);
        auto& e = *m.services.exporter;
        QSignalSpy done(&e, &IExporter::finished);
        const QString path = m.file("a.svg");
        e.start(s->snapshot(), s->assets(), {ExportFormat::Svg, path, 1, false});
        Command clear{QStringLiteral("x"), {}, {}, {}};
        for (const auto& o : s->document().inOrder()) clear.changes << Change{o, nullptr};
        s->document().apply(clear);
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 60000);
        QCOMPARE(read(path).count("<path"), 500);
    }
    void hiddenPictureData_data() {
        QTest::addColumn<QByteArray>("format");
        for (const char* f : {"jpeg", "png", "webp"}) QTest::newRow(f) << QByteArray(f);
    }
    void hiddenPictureData() {                             // for example the place where a photo was taken
        QFETCH(QByteArray, format);
        QImage i(64, 48, QImage::Format_RGB32);
        for (int y = 0; y < 48; ++y) for (int x = 0; x < 64; ++x) i.setPixel(x, y, qRgb(x * 4, y * 5, 90));
        i.setColorSpace(QColorSpace::AdobeRgb);
        if (format == "png") i.setText(QStringLiteral("Comment"), QStringLiteral("SECRETPLACE"));
        QByteArray file;
        { QBuffer f(&file); QVERIFY(i.save(&f, format.constData(), 90)); }
        if (format == "jpeg") {
            const QByteArray body = "Exif\0\0SECRETPLACE", comment = "SECRETPLACE";
            const auto part = [](char kind, const QByteArray& b) { return QByteArray("\xff") + kind + char(0) + char(b.size() + 2) + b; };
            file.insert(2, part('\xe1', QByteArray("Exif\0\0SECRETPLACE", 17)) + part('\xfe', comment) + part('\xed', body));
            file += "SECRETPLACE behind the end";
        }
        if (format == "webp") {
            file += QByteArray("EXIF\x0c\0\0\0SECRETPLACE\0", 20);
            qToLittleEndian<quint32>(quint32(file.size() - 8), file.data() + 4);
        }
        QVERIFY(file.contains("SECRETPLACE") || format == "png");
        const QByteArray plain = exporting::withoutHiddenData(file, format);
        QVERIFY(!plain.isEmpty() && !plain.contains("SECRETPLACE") && !plain.contains("Comment"));
        const QImage before = QImage::fromData(file), after = QImage::fromData(plain);
        QVERIFY(!after.isNull());
        QCOMPARE(after, before);
        QCOMPARE(after.colorSpace(), before.colorSpace());
        QRandomGenerator r(5);
        for (int k = 0; k < 3000; ++k) {                   // damaged files: no crash
            QByteArray d = file.left(k % 3 ? file.size() : r.bounded(int(file.size())));
            for (int n = 0; n < 3 && !d.isEmpty(); ++n) d[r.bounded(int(d.size()))] = char(r.bounded(256));
            exporting::withoutHiddenData(d, format);
        }
        BoardSnapshot b;
        b.boardId = newId();
        Object o;
        o.data = ImageData{m.assets.put(file, QStringLiteral("image/") + QString::fromLatin1(format)), {64, 48}, {64, 48}};
        b.objects << makeObject(o);
        for (const auto kind : {ExportFormat::Svg, ExportFormat::Pdf, ExportFormat::Eps, ExportFormat::Jpg, ExportFormat::Png}) {
            const QString path = m.file("hidden.out");
            QCOMPARE(m.run(b, {kind, path, 1, true}), QString());
            const QByteArray out = read(path);
            QVERIFY(!out.contains("SECRETPLACE"));
            if (kind != ExportFormat::Svg) continue;
            const qsizetype at = out.indexOf(";base64,") + 8;
            QVERIFY(at > 8);
            QCOMPARE(QByteArray::fromBase64(out.mid(at, out.indexOf('"', at) - at)), plain);
        }
    }
    void svgIsSafe() {
        const QByteArray evil = evilSvg();
        for (const bool whole : {true, false}) {
            const auto c = exporting::cleanSvg(evil, QStringLiteral("p-"), whole);
            QVERIFY(c.ok);
            for (const char* bad : {"evil", "alert", "secret", "script", "foreign", "onload", "onclick", "@import"}) QVERIFY2(!c.content.contains(bad), bad);
            QVERIFY(c.content.contains("id=\"p-g\"") && c.content.contains("\"#p-g\"") && c.content.contains("base64,AAAA"));
        }
        BoardSnapshot b = everything(m.assets);
        for (int k = 0; k < 3; ++k) {
            Object o;
            o.origin = {200.0 * k, 700};
            o.data = ImageData{m.assets.put(k == 1 ? photo({160, 80}, 6) : evil, k == 1 ? QStringLiteral("image/jpeg") : QStringLiteral("image/svg+xml")), {80, k == 1 ? 160.0 : 80.0}, {80, 80}};
            b.objects << makeObject(o);
        }
        b.objects << put(b.objects[b.objects.size() - 3]) << put(text({0, 0}, 100, {{QStringLiteral("<script>&\u0001\"'") + QChar(0xd800), QStringLiteral("a'\"><b"), 20, false, false, false, 0xff000000}}));
        const QString path = m.file("a.svg");
        QCOMPARE(m.run(b, {ExportFormat::Svg, path, 1, true}), QString());
        QFile::remove(keep(QStringLiteral("safe.svg")));
        QFile::copy(path, keep(QStringLiteral("safe.svg")));
        const QByteArray d = read(path);
        QXmlStreamReader x(d);
        int images = 0;
        QSet<QString> ids, used;
        while (!x.atEnd()) {
            if (x.readNext() != QXmlStreamReader::StartElement) continue;
            QVERIFY(x.name() != QLatin1String("script") && x.name() != QLatin1String("foreignObject"));
            images += x.name() == QLatin1String("image");
            for (const auto& a : x.attributes()) {
                if (a.name() == QLatin1String("id")) { QVERIFY(!ids.contains(a.value().toString())); ids.insert(a.value().toString()); }
                if (a.name() != QLatin1String("href")) continue;
                QVERIFY(a.value().startsWith(u'#') || a.value().startsWith(QLatin1String("data:image/")));
                if (a.value().startsWith(u'#')) used.insert(a.value().mid(1).toString());
                if (a.value().startsWith(QLatin1String("data:image/svg+xml;base64,")))
                    QVERIFY(!QByteArray::fromBase64(a.value().mid(26).toLatin1()).contains("alert"));
            }
        }
        QVERIFY2(!x.hasError(), qPrintable(x.errorString()));
        QVERIFY(ids.contains(used));
        QCOMPARE(images, 2 + 1 + 2);                       // two pictures, one PDF page, the SVG file once, the turned photo
        drawSvg(path, m.services.exporter->plan(b, {}).area.size(), 1).save(keep(QStringLiteral("safe-svg.png")));
    }
};
WB_TEST_MAIN(T)
#include "test_files.moc"
