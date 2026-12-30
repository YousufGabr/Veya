#include "ExportKit.h"
#include "Grain.h"
#include <QBuffer>
#include <QCryptographicHash>
#include <QDirIterator>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainterPath>
#include <QProcess>
#include <QStandardPaths>
#include <QSvgRenderer>
#include <QUrl>
#include <cmath>
#include <fpdf_edit.h>
#include <fpdf_formfill.h>
#include <fpdf_text.h>
#include <fpdfview.h>

namespace exportkit {

QByteArray read(const QString& path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }
QString keep(const QString& name) {
    const QDir d(QCoreApplication::applicationDirPath() + QStringLiteral("/../export-samples"));
    d.mkpath(QStringLiteral("."));
    return QDir::cleanPath(d.filePath(name));
}

Content::Content() {
    static const QHash<QString, QString> files = [] {
        QHash<QString, QString> h;
        QDirIterator i(QStringLiteral(WB_EMOJI_DIR), QDir::Dirs | QDir::NoDotAndDotDot);
        while (i.hasNext()) {
            const QString d = i.next();
            const QString code = QJsonDocument::fromJson(read(d + QStringLiteral("/metadata.json"))).object().value(QStringLiteral("unicode")).toString();
            h.insert(QString(code).replace(u' ', u'-'), d + QStringLiteral("/flat.svg"));
        }
        return h;
    }();
    m_files = files;
}
QByteArray Content::emojiSvg(const QString& code) const {
    return QThread::currentThread() == qApp->thread() && m_files.contains(code) ? read(m_files.value(code)) : QByteArray();
}
void Content::paint(QPainter& p, const Object& o, IAssetStore& assets) {
    const QRectF r = localBounds(o);
    if (const auto* e = o.as<EmojiData>()) {
        if (!m_files.contains(e->code)) { p.fillRect(r, Qt::lightGray); return; }
        QSvgRenderer svg(read(m_files.value(e->code)));
        svg.setAspectRatioMode(Qt::KeepAspectRatio);
        svg.render(&p, r);
    } else if (const auto* i = o.as<ImageData>()) {
        QByteArray data = assets.get(i->asset);
        QBuffer b(&data);
        QImageReader reader(&b);
        reader.setAutoTransform(true);
        const QImage q = reader.read();
        if (q.isNull()) p.fillRect(r, Qt::lightGray); else p.drawImage(r, q);
    } else if (const auto* d = o.as<PdfPageData>()) {
        const QByteArray data = assets.get(d->asset);
        const QSize size = (d->size * 300 / 96).toSize();
        const QImage q = PdfiumThread::instance().run([&] {
            QImage g(size, QImage::Format_RGB32);
            g.fill(Qt::white);
            FPDF_DOCUMENT doc = FPDF_LoadMemDocument64(data.constData(), size_t(data.size()), nullptr);
            FPDF_PAGE page = doc ? FPDF_LoadPage(doc, d->page) : nullptr;
            if (!page) { if (doc) FPDF_CloseDocument(doc); return QImage(); }
            FPDF_BITMAP bitmap = FPDFBitmap_CreateEx(g.width(), g.height(), FPDFBitmap_BGRx, g.bits(), int(g.bytesPerLine()));
            FPDF_RenderPageBitmap(bitmap, page, 0, 0, g.width(), g.height(), 0, 0);
            FPDFBitmap_Destroy(bitmap);
            FPDF_ClosePage(page);
            FPDF_CloseDocument(doc);
            return g;
        }).result();
        if (q.isNull()) p.fillRect(r, Qt::lightGray); else p.drawImage(r, q);
    }
}

QVector<QPolygonF> Ink::grainOutline(const Object& o, qsizetype maxPoints) const {
    QPainterPath shape;
    for (const auto& r : m_ink.outline(o, 0.05)) { shape.addPolygon(r); shape.closeSubpath(); }
    const QRectF b = shape.boundingRect();
    const QPointF offset = o.as<FragmentData>() ? o.as<FragmentData>()->grainOffset : QPointF();
    for (double step = 0.5;; step *= 1.5) {
        // A picture of the shape answers "is this point inside" quickly.
        QImage inside(QSize(int(b.width() / step) + 2, int(b.height() / step) + 2), QImage::Format_Grayscale8);
        inside.fill(0);
        QPainter p(&inside);
        p.scale(1 / step, 1 / step);
        p.translate(-b.topLeft());
        p.fillPath(shape, Qt::white);
        p.end();
        QVector<QPolygonF> out;
        for (int y = 0; y < inside.height(); ++y) {
            const uchar* line = inside.constScanLine(y);
            int from = -1;
            for (int x = 0; x <= inside.width(); ++x) {
                const QPointF at = b.topLeft() + QPointF(x + 0.5, y + 0.5) * step;
                const bool on = x < inside.width() && line[x] > 127 && grain(at + offset, 0.5f) > 0.5f;
                if (on && from < 0) from = x;
                if (!on && from >= 0) { out << QPolygonF(QRectF(b.topLeft() + QPointF(from, y) * step, QSizeF((x - from) * step, step))).sliced(0, 4); from = -1; }
            }
        }
        if (out.size() * 4 <= maxPoints) return out;
    }
}

AssetHash Assets::put(const QByteArray& d, const QString& mime) {
    const auto h = QCryptographicHash::hash(d, QCryptographicHash::Sha256);
    map.insert(h, {d, mime});
    return h;
}

Bench::Bench() : ink(std::make_unique<Ink>(*services.ink)) {
#ifndef WB_REAL_CONTENT
    services.content = &content;
#endif
#ifndef WB_REAL_INK
    services.ink = ink.get();
#endif
}
QString Bench::run(const BoardSnapshot& b, ExportOptions o, int timeoutMs) {
    auto& e = *services.exporter;
    QSignalSpy done(&e, &IExporter::finished), failed(&e, &IExporter::failed);
    e.start(b, assets, o);
    if (!QTest::qWaitFor([&] { return !done.isEmpty() || !failed.isEmpty(); }, timeoutMs)) { e.cancel(); return QStringLiteral("time is up"); }
    return failed.isEmpty() ? QString() : failed[0][0].toString();
}
QImage Bench::reference(const BoardSnapshot& b, QRectF area, double scale, bool pattern) {
    QImage i(int(area.width() * scale + 1e-6), int(area.height() * scale + 1e-6), QImage::Format_RGBX8888);   // as in the plan
    QPainter p(&i);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    p.scale(i.width() / area.width(), i.height() / area.height());
    p.translate(-area.topLeft());
    const exporting::BoardPainter painter(services, assets, b, 0.02);
    painter.background(p, area, pattern);
    for (const auto& o : b.objects) if (exporting::drawnBounds(*o).intersects(area)) painter.draw(p, *o, true);
    return i;
}

ObjectPtr put(ObjectPtr o, double rotation) {
    Object q = *o;
    q.id = newId();
    q.rotation = rotation;
    return makeObject(std::move(q));
}
ObjectPtr text(QPointF c, double width, const QVector<TextRun>& runs) {
    Object o;
    o.origin = c;
    o.data = TextBoxData{float(width), 100, runs, false};
    return makeObject(std::move(o));
}
QByteArray photo(QSize s, int orientation) {
    QImage i(s, QImage::Format_RGB32);
    for (int y = 0; y < s.height(); ++y) for (int x = 0; x < s.width(); ++x)
        i.setPixel(x, y, qRgb(x * 255 / s.width(), y * 255 / s.height(), (x / 16 + y / 16) % 2 ? 200 : 60));
    QByteArray b;
    QBuffer f(&b);
    f.open(QIODevice::WriteOnly);
    i.save(&f, "JPG", 95);
    if (orientation) {
        QByteArray exif("Exif\0\0MM\0*\0\0\0\x08\0\x01\x01\x12\0\x03\0\0\0\x01\0", 6 + 8 + 2 + 9);
        exif += QByteArray("\0", 1) + char(orientation) + QByteArray("\0\0\0\0\0\0", 6);
        const int n = int(exif.size()) + 2;
        b.insert(2, QByteArray("\xff\xe1", 2) + char(n >> 8) + char(n & 255) + exif);
    }
    return b;
}

BoardSnapshot everything(Assets& a, bool dark) {
    const QRgb ink = dark ? 0xfff0f0f0 : 0xff202020;
    const QRgb marker = dark ? 0xff705800 : 0xffffe600;
    BoardSnapshot b;
    b.boardId = newId();
    b.title = QStringLiteral("Everything <&> \u0645\u0631\u062d\u0628\u0627");
    b.style.background = dark ? 0xff1e2a30 : 0xfffffdf5;
    b.style.pattern = Pattern::Dots;
    const auto wave = [&](QPointF at, Texture t, float w, QRgb c) {
        StrokeData s{t, c, w, {}};
        for (int i = 0; i <= 60; ++i) s.points << InkPoint{i * 4.f, float(18 * std::sin(i * 0.25)), float(0.5 + 0.45 * std::sin(i * 0.2))};
        Object o;
        o.data = s;
        const auto p = recentred(std::move(o));
        return moved(p, at - p->origin);
    };
    const QString family = QStringLiteral("Segoe UI");
    auto& v = b.objects;
    v << wave({140, 30}, Texture::Pen, 5, ink) << wave({140, 90}, Texture::Ink, 6, dark ? 0xff80b0ff : 0xff1040a0) << wave({140, 150}, Texture::Pencil, 14, ink)
      << put(wave({420, 60}, Texture::Pencil, 24, 0xff30a060), 35)
      << wbtest::shape(ShapeKind::Line, {600, 60}, {160, 80}, 4, ink) << put(wbtest::shape(ShapeKind::Polygon, {760, 70}, {120, 80}, 6, 0xffd03030), 20)
      << put(wbtest::shape(ShapeKind::Ellipse, {780, 90}, {140, 70}, 5, 0xff2090d0), -30);
    Object f;
    f.origin = {930, 70};
    f.data = FragmentData{{QPolygonF{{-60, -40}, {60, -40}, {60, 40}, {-60, 40}}, QPolygonF{{-25, -15}, {25, -15}, {0, 22}}}, Texture::Pen, 0xff8030a0, {}};
    v << makeObject(f);
    v << put(wbtest::image({120, 300}, a.map, {200, 140}, 0xff3080c0));
    { Object o; o.origin = {330, 300}; o.data = ImageData{a.put(photo({320, 200}), QStringLiteral("image/jpeg")), {200, 125}, {320, 200}}; o.rotation = 15; v << makeObject(o); }
    { Object o = *wbtest::pdfPage({620, 420}, a.map); auto d = *o.as<PdfPageData>(); d.size = {300, 300 * 842 / 595.0}; o.data = d; o.rotation = -12; v << makeObject(o); }
    v << put(wbtest::note({900, 280}, QStringLiteral("A sticky note\nwith two lines")), 8) << wbtest::emoji({830, 200}, QStringLiteral("1f600"))
      << put(wbtest::emoji({960, 220}, QStringLiteral("1f680")), 45);
    v << text({150, 480}, 280, {{QStringLiteral("Plain words, "), family, 22, false, false, false, ink}, {QStringLiteral("bold"), family, 22, true, false, false, 0xffd03030},
                                {QStringLiteral(" and "), family, 22, false, false, false, ink}, {QStringLiteral("italic underlined"), family, 22, false, true, true, 0xff2090d0},
                                {QStringLiteral(" text that wraps.\n\u0645\u0631\u062d\u0628\u0627 \u0628\u0643 abc \u0634\u0643\u0631\u0627"), family, 22, false, false, false, ink}})
      << put(text({420, 600}, 300, {{QStringLiteral("Smile \U0001F600 and \U0001F680 inside text"), QStringLiteral("Georgia"), 26, false, false, false, ink}}), -10)
      << text({900, 480}, 220, {{QStringLiteral("Searchable words under a marker"), family, 24, false, false, false, ink}});
    // Highlighter over text, over the PDF page, over itself, and ink above it again.
    v << wbtest::stroke({790, 450}, {1010, 452}, Texture::Highlighter, 26, marker) << wbtest::stroke({790, 462}, {960, 470}, Texture::Highlighter, 26, marker)
      << put(wbtest::stroke({520, 330}, {740, 330}, Texture::Highlighter, 40, dark ? 0xff206020 : 0xff80ff80), -12) << wave({850, 600}, Texture::Pen, 4, ink)
      << wbtest::stroke({760, 600}, {960, 600}, Texture::Highlighter, 30, marker) << put(wbtest::shape(ShapeKind::Line, {860, 610}, {150, 10}, 5, 0xffd03030));
    QByteArray z;
    for (auto& o : v) { Object q = *o; q.z = z = Document::zBetween(z, {}); o = makeObject(std::move(q)); }
    return b;
}

QImage drawPdf(const QByteArray& data, QPointF from, double scale, QSize pixels) {
    return PdfiumThread::instance().run([&] {
        FPDF_DOCUMENT d = FPDF_LoadMemDocument64(data.constData(), size_t(data.size()), nullptr);
        FPDF_PAGE p = d ? FPDF_LoadPage(d, 0) : nullptr;
        if (!p) return QImage();
        QImage q(pixels, QImage::Format_RGB32);
        q.fill(0xffff00ff);
        FPDF_BITMAP b = FPDFBitmap_CreateEx(q.width(), q.height(), FPDFBitmap_BGRx, q.bits(), int(q.bytesPerLine()));
        const FS_MATRIX m{float(scale), 0, 0, float(scale), float(-from.x() * scale), float(-from.y() * scale)};
        const FS_RECTF clip{0, 0, float(q.width()), float(q.height())};
        FPDF_RenderPageBitmapWithMatrix(b, p, &m, &clip, 0);
        FPDFBitmap_Destroy(b);
        FPDF_ClosePage(p);
        FPDF_CloseDocument(d);
        return q;
    }).result();
}

template <class F> static auto onPage(const QByteArray& data, F f) {
    return PdfiumThread::instance().run([&] {
        FPDF_DOCUMENT d = FPDF_LoadMemDocument64(data.constData(), size_t(data.size()), nullptr);
        FPDF_PAGE p = d ? FPDF_LoadPage(d, 0) : nullptr;
        FPDF_TEXTPAGE t = p ? FPDFText_LoadPage(p) : nullptr;
        auto r = f(d, p, t);
        if (t) FPDFText_ClosePage(t);
        if (p) FPDF_ClosePage(p);
        if (d) FPDF_CloseDocument(d);
        return r;
    }).result();
}
PdfFacts readPdf(const QByteArray& data) {
    return onPage(data, [](FPDF_DOCUMENT d, FPDF_PAGE p, FPDF_TEXTPAGE t) {
        PdfFacts f;
        if (!p) return f;
        f.pages = FPDF_GetPageCount(d);
        f.size = {FPDF_GetPageWidthF(p), FPDF_GetPageHeightF(p)};
        const std::function<void(FPDF_PAGEOBJECT)> look = [&](FPDF_PAGEOBJECT o) {
            const int type = FPDFPageObj_GetType(o);
            if (type == FPDF_PAGEOBJ_IMAGE) {
                unsigned w = 0, h = 0;
                FPDFImageObj_GetImagePixelSize(o, &w, &h);
                f.imageSizes << QSize(int(w), int(h));
                ++f.images;
            } else if (type == FPDF_PAGEOBJ_FORM) {
                ++f.forms;
                for (int k = 0; k < FPDFFormObj_CountObjects(o); ++k) look(FPDFFormObj_GetObject(o, unsigned(k)));
            }
        };
        for (int k = 0; k < FPDFPage_CountObjects(p); ++k) look(FPDFPage_GetObject(p, k));
        QVector<ushort> b(FPDFText_CountChars(t) + 1);
        const int n = FPDFText_GetText(t, 0, int(b.size()) - 1, b.data());
        f.text = QString::fromUtf16(reinterpret_cast<const char16_t*>(b.constData()), std::max(0, n - 1));
        return f;
    });
}
bool selectInPdf(const QByteArray& data, const QString& words, QVector<QRectF>* boxes) {
    return onPage(data, [&](FPDF_DOCUMENT, FPDF_PAGE p, FPDF_TEXTPAGE t) {
        if (!t) return false;
        FPDF_SCHHANDLE h = FPDFText_FindStart(t, reinterpret_cast<FPDF_WIDESTRING>(words.utf16()), 0, 0);
        const bool found = FPDFText_FindNext(h);
        if (found && boxes) {
            const int from = FPDFText_GetSchResultIndex(h), n = FPDFText_CountRects(t, from, FPDFText_GetSchCount(h));
            for (int i = 0; i < n; ++i) {
                double l, top, r, b;
                FPDFText_GetRect(t, i, &l, &top, &r, &b);
                *boxes << QRectF(QPointF(l, FPDF_GetPageHeightF(p) - top), QPointF(r, FPDF_GetPageHeightF(p) - b));
            }
        }
        FPDFText_FindClose(h);
        return found;
    });
}
int findInPdf(const QByteArray& data, const QString& words) {
    return onPage(data, [&](FPDF_DOCUMENT, FPDF_PAGE, FPDF_TEXTPAGE t) {
        FPDF_SCHHANDLE h = FPDFText_FindStart(t, reinterpret_cast<FPDF_WIDESTRING>(words.utf16()), 0, 0);
        int n = 0;
        while (FPDFText_FindNext(h)) ++n;
        FPDFText_FindClose(h);
        return n;
    });
}

QImage drawSvg(const QString& path, QSizeF size, double scale) {
    const QString edge = QStringLiteral("C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe");
    if (!QFileInfo::exists(edge)) return {};
    QTemporaryDir d;
    // Inside a page of its own, because a file shown directly gets scroll bars.
    const QString page = d.filePath(QStringLiteral("page.html")), shot = d.filePath(QStringLiteral("shot.png"));
    { QFile f(page); if (!f.open(QIODevice::WriteOnly)) return {};
      f.write("<body style='margin:0;overflow:hidden'><img style='display:block' src='" + QUrl::fromLocalFile(path).toEncoded() + "'>"); }
    // Edge now and then draws the picture but does not end, or does not start; hence the watching and the second try.
    QImage result;
    for (int attempt = 0; attempt < 3 && result.isNull(); ++attempt) {
        QProcess p;
        p.start(edge, {QStringLiteral("--headless=new"), QStringLiteral("--disable-gpu"), QStringLiteral("--no-first-run"), QStringLiteral("--hide-scrollbars"),
                       QStringLiteral("--force-color-profile=srgb"), QStringLiteral("--allow-file-access-from-files"), QStringLiteral("--force-device-scale-factor=%1").arg(scale),
                       QStringLiteral("--window-size=%1,%2").arg(std::ceil(size.width())).arg(std::ceil(size.height())),
                       QStringLiteral("--user-data-dir=") + QDir::toNativeSeparators(d.filePath(QStringLiteral("profile%1").arg(attempt))),
                       QStringLiteral("--screenshot=") + QDir::toNativeSeparators(shot), QUrl::fromLocalFile(page).toString()});
        for (int i = 0; i < 250 && result.isNull(); ++i) {
            const bool ended = p.waitForFinished(100);
            result = QImageReader(shot).read();
            if (ended && result.isNull()) { QTest::qWait(300); result = QImageReader(shot).read(); break; }
        }
        if (p.state() != QProcess::NotRunning && !p.waitForFinished(3000)) { p.kill(); p.waitForFinished(5000); }
    }
    return result;
}
QImage drawEps(const QString& path, QSizeF size, double scale) {
    QString program;
    for (const char* n : {"gswin64c", "gs", "mgs"}) if (program.isEmpty()) program = QStandardPaths::findExecutable(QString::fromLatin1(n));
    if (program.isEmpty()) return {};
    QTemporaryDir d;
    const QString shot = d.filePath(QStringLiteral("shot.png"));
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(program, {QStringLiteral("-q"), QStringLiteral("-dSAFER"), QStringLiteral("-dBATCH"), QStringLiteral("-dNOPAUSE"), QStringLiteral("-dEPSCrop"),
                      QStringLiteral("-sDEVICE=png16m"), QStringLiteral("-dGraphicsAlphaBits=4"), QStringLiteral("-dTextAlphaBits=4"),
                      QStringLiteral("-r%1").arg(96 * scale), QStringLiteral("-sOutputFile=") + shot, path});
    p.closeWriteChannel();
    if (!p.waitForFinished(60000)) { p.kill(); p.waitForFinished(5000); }
    const QByteArray said = p.readAll();
    const QImage all(shot);
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0 || !said.trimmed().isEmpty() || all.isNull()) {
        qWarning().noquote() << "Ghostscript:" << p.exitCode() << said.left(2000);
        QImage wrong((size * scale).toSize(), QImage::Format_RGB32);          // an error in the file must not look like a missing program
        wrong.fill(0xffff00ff);
        return wrong;
    }
    const QSize wanted(int(size.width() * scale + 1e-6), int(size.height() * scale + 1e-6));
    return all.copy(QRect(QPoint(0, std::max(0, all.height() - int(std::lround(size.height() * scale)))), wanted));   // the origin is at the bottom
}
QByteArray formPdf() {
    QByteArrayList o;
    const auto stream = [](const QByteArray& dict, const QByteArray& s) { return "<<" + dict + "/Length " + QByteArray::number(s.size()) + ">>stream\n" + s + "\nendstream"; };
    const QByteArray box = "/Type/XObject/Subtype/Form/BBox[0 0 100 20]/Resources<</Font<</F1 5 0 R>>>>";
    const QByteArray font = "/DA(/F1 12 Tf 0 0 0.8 rg)";
    o << "<</Type/Catalog/Pages 2 0 R/AcroForm<</NeedAppearances true/DR<</Font<</F1 5 0 R>>>>" + font + "/Fields[7 0 R 8 0 R 9 0 R]>>>>"
      << "<</Type/Pages/Count 1/Kids[3 0 R]>>"
      << "<</Type/Page/Parent 2 0 R/MediaBox[0 0 300 200]/Resources<</Font<</F1 5 0 R>>>>/Contents 4 0 R/Annots[6 0 R 7 0 R 8 0 R 9 0 R 10 0 R 11 0 R]>>"
      << stream("", "BT /F1 14 Tf 20 170 Td (Original words) Tj ET")
      << "<</Type/Font/Subtype/Type1/BaseFont/Helvetica>>"
      << "<</Type/Annot/Subtype/Square/F 4/Rect[200 150 280 190]/C[1 0 0]/AP<</N 12 0 R>>>>"                       // 6 comment with appearance
      << "<</Type/Annot/Subtype/Widget/FT/Tx/T(a)/F 4/Rect[20 120 120 140]/V(Prepared)" + font + "/AP<</N 13 0 R>>>>"  // 7 field with appearance
      << "<</Type/Annot/Subtype/Widget/FT/Tx/T(b)/F 4/Rect[20 90 120 110]/V(Unprepared)" + font + ">>"             // 8 field without
      << "<</Type/Annot/Subtype/Widget/FT/Btn/T(c)/F 4/Rect[150 90 170 110]/V/On/AS/On/AP<</N<</On 14 0 R/Off 15 0 R>>>>>>"  // 9 ticked box
      << "<</Type/Annot/Subtype/Highlight/F 4/Rect[18 164 120 186]/C[1 1 0]/QuadPoints[18 186 120 186 18 164 120 164]>>"       // 10 comment without
      << "<</Type/Annot/Subtype/Square/F 2/Rect[200 20 280 60]/C[0 1 0]/AP<</N 12 0 R>>>>"                       // 11 hidden
      << stream("/Type/XObject/Subtype/Form/BBox[0 0 80 40]", "0.9 0.1 0.1 rg 0 0 80 40 re f")
      << stream(box, "0.8 0.9 1 rg 0 0 100 20 re f /Tx BMC BT /F1 12 Tf 0 g 4 5 Td (Prepared) Tj ET EMC")
      << stream("/Type/XObject/Subtype/Form/BBox[0 0 20 20]", "0 0.5 0 rg 0 0 20 20 re f")
      << stream("/Type/XObject/Subtype/Form/BBox[0 0 20 20]", "0.5 g 0 0 20 20 re f");
    QByteArray d = "%PDF-1.7\n";
    for (qsizetype i = 0; i < o.size(); ++i) d += QByteArray::number(i + 1) + " 0 obj\n" + o[i] + "\nendobj\n";
    return d + "trailer<</Size 16/Root 1 0 R>>\n%%EOF\n";
}
QImage canvasView(const QByteArray& data) {
    return PdfiumThread::instance().run([&] {
        QImage i;
        FPDF_DOCUMENT d = FPDF_LoadMemDocument64(data.constData(), size_t(data.size()), nullptr);
        if (!d) return i;
        FPDF_FORMFILLINFO info{};
        info.version = 1;
        info.FFI_Invalidate = [](FPDF_FORMFILLINFO*, FPDF_PAGE, double, double, double, double) {};
        info.FFI_OutputSelectedRect = [](FPDF_FORMFILLINFO*, FPDF_PAGE, double, double, double, double) {};
        info.FFI_SetCursor = [](FPDF_FORMFILLINFO*, int) {};
        info.FFI_SetTimer = [](FPDF_FORMFILLINFO*, int, TimerCallback) { return 0; };
        info.FFI_KillTimer = [](FPDF_FORMFILLINFO*, int) {};
        info.FFI_GetLocalTime = [](FPDF_FORMFILLINFO*) { return FPDF_SYSTEMTIME{}; };
        info.FFI_GetPage = [](FPDF_FORMFILLINFO*, FPDF_DOCUMENT, int) -> FPDF_PAGE { return nullptr; };
        info.FFI_GetRotation = [](FPDF_FORMFILLINFO*, FPDF_PAGE) { return 0; };
        info.FFI_ExecuteNamedAction = [](FPDF_FORMFILLINFO*, FPDF_BYTESTRING) {};
        FPDF_FORMHANDLE form = FPDFDOC_InitFormFillEnvironment(d, &info);
        FPDF_SetFormFieldHighlightAlpha(form, 0);
        FPDF_PAGE p = FPDF_LoadPage(d, 0);
        FORM_OnAfterLoadPage(p, form);
        i = QImage(int(FPDF_GetPageWidthF(p) * 2), int(FPDF_GetPageHeightF(p) * 2), QImage::Format_RGB32);
        i.fill(Qt::white);
        FPDF_BITMAP b = FPDFBitmap_CreateEx(i.width(), i.height(), FPDFBitmap_BGRx, i.bits(), int(i.bytesPerLine()));
        FPDF_RenderPageBitmap(b, p, 0, 0, i.width(), i.height(), 0, FPDF_ANNOT);
        FPDF_FFLDraw(form, b, p, 0, 0, i.width(), i.height(), 0, FPDF_ANNOT);
        FPDFBitmap_Destroy(b);
        FORM_OnBeforeClosePage(p, form);
        FPDF_ClosePage(p);
        FPDFDOC_ExitFormFillEnvironment(form);
        FPDF_CloseDocument(d);
        return i;
    }).result();
}
QByteArray evilSvg() {
    return R"svg(<?xml version="1.0"?><!DOCTYPE svg [<!ENTITY x "y">]><svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" viewBox="0 0 10 10" onload="alert(1)">
            <script>alert(2)</script><style>@import url(http://evil/a.css);</style><style>.a{fill:url( 'http://evil/b' );stroke:url(#g)}</style>
            <image href="http://evil/c.png" width="1" height="1"/><image xlink:href="data:image/png;base64,AAAA" width="1" height="1"/>
            <foreignObject><b xmlns="http://www.w3.org/1999/xhtml">x</b></foreignObject><a xlink:href="javascript:alert(3)"><rect id="g" class="a" width="4" height="4" onclick="alert(4)"/></a>
            <use xlink:href="#g"/><use href="file:///c:/secret.svg#x"/><set attributeName="href" to="http://evil/d"/></svg>)svg";
}
}  // namespace exportkit
