// PDF: QPdfWriter draws the ink, text and emojis; PDFium puts these layers and imported pages together.
#include "BoardPainter.h"
#include "PdfiumThread.h"
#include <QBuffer>
#include <QPdfWriter>
#include <cmath>
#include <fpdf_edit.h>
#include <fpdf_flatten.h>
#include <fpdf_formfill.h>
#include <fpdf_ppo.h>
#include <fpdf_save.h>
#include <fpdf_transformpage.h>
#include <fpdfview.h>

namespace wb::exporting {
namespace {

enum class LayerKind { Normal, Highlighter, PdfPage };
struct Layer {
    LayerKind kind;
    QVector<qsizetype> objects;
    int page = -1;                       // in the file of layers
};

// An imported PDF, opened for this export only: what is changed here never reaches the board's file.
struct OpenPdf {
    explicit OpenPdf(QByteArray d) : data(std::move(d)) {
        doc = data.isEmpty() ? nullptr : FPDF_LoadMemDocument64(data.constData(), size_t(data.size()), nullptr);
        if (!doc) return;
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
        form = FPDFDOC_InitFormFillEnvironment(doc, &info);
        if (form) FPDF_SetFormFieldHighlightAlpha(form, 0);
    }
    ~OpenPdf() {
        if (form) FPDFDOC_ExitFormFillEnvironment(form);
        if (doc) FPDF_CloseDocument(doc);
    }
    // Makes filled-in fields and comments part of the page's content, which is all that can be embedded.
    void flatten(int number) const {
        FPDF_PAGE p = FPDF_LoadPage(doc, number);
        if (!p) return;
        // Many files leave the look of fields and comments to the reader. PDFium creates it while drawing them.
        if (form) FORM_OnAfterLoadPage(p, form);
        if (FPDF_BITMAP b = FPDFBitmap_Create(8, 8, 0)) {
            FPDF_RenderPageBitmap(b, p, 0, 0, 8, 8, 0, FPDF_ANNOT);
            if (form) FPDF_FFLDraw(form, b, p, 0, 0, 8, 8, 0, FPDF_ANNOT);
            FPDFBitmap_Destroy(b);
        }
        if (form) FORM_OnBeforeClosePage(p, form);
        FPDFPage_Flatten(p, FLAT_NORMALDISPLAY);
        FPDF_ClosePage(p);
    }
    QByteArray data;
    FPDF_DOCUMENT doc = nullptr;
    FPDF_FORMFILLINFO info{};
    FPDF_FORMHANDLE form = nullptr;
};

// Everything that keeps its original page must be known to PDFium.
struct Originals {
    QHash<AssetHash, std::shared_ptr<OpenPdf>> files;       // used and destroyed only on PDFium's thread
    ~Originals() { PdfiumThread::instance().run([this] { files.clear(); }).waitForFinished(); }
    bool usable(const PdfPageData& p, IAssetStore& assets) {
        const bool known = files.contains(p.asset);
        const QByteArray data = known ? QByteArray() : assets.get(p.asset);
        return PdfiumThread::instance().run([&] {
            if (!known) files.insert(p.asset, std::make_shared<OpenPdf>(data));
            const FPDF_DOCUMENT doc = files.value(p.asset)->doc;
            FPDF_PAGE q = doc ? FPDF_LoadPage(doc, p.page) : nullptr;
            if (q) FPDF_ClosePage(q);
            return q != nullptr;
        }).result();
    }
};

// Objects in as few layers as possible. An object may join an earlier layer if nothing between touches it.
// What touches what is decided on a coarse grid, which only ever errs on the safe side.
QVector<Layer> makeLayers(const QVector<ObjectPtr>& objects, const QRectF& area, const QSet<qsizetype>& pages) {
    constexpr int Cells = 256;
    std::vector<int> top(size_t(Cells * Cells), -1);  // highest layer in each cell
    QVector<Layer> layers;
    const auto cell = [&](double v, double from, double length) { return std::clamp(int((v - from) / length * Cells), 0, Cells - 1); };
    for (qsizetype i = 0; i < objects.size(); ++i) {
        const QRectF r = drawnBounds(*objects[i]);
        const int x0 = cell(r.left(), area.left(), area.width()), x1 = cell(r.right(), area.left(), area.width());
        const int y0 = cell(r.top(), area.top(), area.height()), y1 = cell(r.bottom(), area.top(), area.height());
        int below = -1;
        for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) below = std::max(below, top[size_t(y * Cells + x)]);
        const LayerKind kind = pages.contains(i) ? LayerKind::PdfPage : isHighlighter(*objects[i]) ? LayerKind::Highlighter : LayerKind::Normal;
        qsizetype at = kind == LayerKind::PdfPage ? layers.size() : std::max(below, 0);
        while (at < layers.size() && layers[at].kind != kind) ++at;
        if (at == layers.size()) layers << Layer{kind, {}};
        layers[at].objects << i;
        for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) top[size_t(y * Cells + x)] = int(at);
    }
    return layers;
}

// The final page. Every function runs on PDFium's thread.
class Composer {
public:
    Composer(QByteArray layers, QSize page) : m_data(std::move(layers)), m_size(page) {}
    ~Composer() {
        if (m_page) FPDF_ClosePage(m_page);
        for (const auto& f : std::as_const(m_forms)) if (f.object) FPDF_CloseXObject(f.object);
        if (m_out) FPDF_CloseDocument(m_out);
        if (m_layers) FPDF_CloseDocument(m_layers);
    }
    bool begin() {
        m_layers = FPDF_LoadMemDocument64(m_data.constData(), size_t(m_data.size()), nullptr);
        m_out = FPDF_CreateNewDocument();
        if (!m_layers || !m_out) return false;
        m_page = FPDFPage_New(m_out, 0, m_size.width(), m_size.height());
        return m_page != nullptr;
    }
    bool addLayer(int number, const char* blend) {
        FPDF_XOBJECT x = FPDF_NewXObjectFromPage(m_out, m_layers, number);
        if (!x) return false;
        const bool ok = insert(x, QTransform(), blend);
        FPDF_CloseXObject(x);
        return ok;
    }
    // toPage: from the object's coordinates to the page, in points from the top left.
    bool addOriginal(const OpenPdf& file, const PdfPageData& d, const QTransform& toPage) {
        const QString key = QString::fromLatin1(d.asset.toHex()) + u' ' + QString::number(d.page);
        if (!m_forms.contains(key)) {
            file.flatten(d.page);
            FPDF_PAGE p = FPDF_LoadPage(file.doc, d.page);
            if (!p) return false;
            Form f;
            if (FPDF_GetPageBoundingBox(p, &f.box)) {
                // Only what is visible in the original may be visible here. PDFium moves the lower left corner of this
                // area to 0, 0. It would apply the rotation as well; that is done below, together with the position.
                f.turns = FPDFPage_GetRotation(p);
                FPDFPage_SetRotation(p, 0);
                FPDFPage_SetMediaBox(p, f.box.left, f.box.bottom, f.box.right, f.box.top);
                FPDFPage_SetCropBox(p, f.box.left, f.box.bottom, f.box.right, f.box.top);
                f.object = FPDF_NewXObjectFromPage(m_out, file.doc, d.page);
            }
            FPDF_ClosePage(p);
            m_forms.insert(key, f);
        }
        const Form f = m_forms.value(key);
        const double w = f.box.right - f.box.left, h = f.box.top - f.box.bottom;
        if (!f.object || w <= 0 || h <= 0) return false;
        QTransform t;                                       // page to a square from 0 to 1, y down, as displayed
        switch (f.turns) {
        case 1: t = {0, 1 / w, 1 / h, 0, 0, 0}; break;
        case 2: t = {-1 / w, 0, 0, 1 / h, 1, 0}; break;
        case 3: t = {0, -1 / w, -1 / h, 0, 1, 1}; break;
        default: t = {1 / w, 0, 0, -1 / h, 0, 1}; break;
        }
        const QTransform flip(1, 0, 0, -1, 0, m_size.height());
        const QTransform place = QTransform(d.size.width(), 0, 0, d.size.height(), -d.size.width() / 2, -d.size.height() / 2) * toPage * flip;
        paper(place);
        return insert(f.object, t * place, nullptr);
    }
    bool finish(Job& job, QIODevice& file, double from) {
        if (!FPDFPage_GenerateContent(m_page)) return false;
        struct Sink : FPDF_FILEWRITE { Output* out; } sink;
        const double expected = double(m_data.size()) + 1;
        Output out(job, file, [&](qint64 n) { job.fraction = from + (0.99 - from) * std::min(1.0, double(n) / expected); });
        sink.version = 1;
        sink.out = &out;
        sink.WriteBlock = [](FPDF_FILEWRITE* self, const void* d, unsigned long n) -> int {
            return static_cast<Sink*>(self)->out->write(static_cast<const char*>(d), qint64(n)) == qint64(n); };
        return FPDF_SaveAsCopy(m_out, &sink, FPDF_NO_INCREMENTAL);
    }
private:
    struct Form { FPDF_XOBJECT object = nullptr; FS_RECTF box{}; int turns = 0; };
    // PDF pages have no color of their own; readers show them on white.
    void paper(const QTransform& place) {
        const auto x = [&](double u, double v) { return float(place.map(QPointF(u, v)).x()); };
        const auto y = [&](double u, double v) { return float(place.map(QPointF(u, v)).y()); };
        FPDF_PAGEOBJECT o = FPDFPageObj_CreateNewPath(x(0, 0), y(0, 0));
        FPDFPath_LineTo(o, x(1, 0), y(1, 0));
        FPDFPath_LineTo(o, x(1, 1), y(1, 1));
        FPDFPath_LineTo(o, x(0, 1), y(0, 1));
        FPDFPath_Close(o);
        FPDFPageObj_SetFillColor(o, 255, 255, 255, 255);
        FPDFPath_SetDrawMode(o, FPDF_FILLMODE_WINDING, false);
        FPDFPage_InsertObject(m_page, o);
    }
    bool insert(FPDF_XOBJECT x, const QTransform& t, const char* blend) {
        FPDF_PAGEOBJECT o = FPDF_NewFormObjectFromXObject(x);
        if (!o) return false;
        const FS_MATRIX m{float(t.m11()), float(t.m12()), float(t.m21()), float(t.m22()), float(t.dx()), float(t.dy())};
        FPDFPageObj_TransformF(o, &m);
        if (blend) FPDFPageObj_SetBlendMode(o, blend);
        FPDFPage_InsertObject(m_page, o);
        return true;
    }
    QByteArray m_data;
    QSize m_size;
    FPDF_DOCUMENT m_layers = nullptr, m_out = nullptr;
    FPDF_PAGE m_page = nullptr;
    QHash<QString, Form> m_forms;
};

}  // namespace

QString writePdf(Job& job, QIODevice& file) {
    const auto& objects = job.board.objects;
    // Qt rounds pages to whole points, so the area grows by less than one point instead.
    const QRectF wanted = job.plan.area;
    const double scale = std::min(72 / UnitsPerInch, MaxPdfPoints / std::max(wanted.width(), wanted.height()));
    const auto points = [&](double v) { return std::clamp(int(std::ceil(v * scale - 1e-6)), 1, int(MaxPdfPoints)); };
    const QSize page(points(wanted.width()), points(wanted.height()));
    QRectF area(QPointF(), QSizeF(page) / scale);
    area.moveCenter(wanted.center());
    QTransform toPage;                     // board to points from the top left
    toPage.scale(scale, scale);
    toPage.translate(-area.left(), -area.top());

    Originals originals;
    QSet<qsizetype> pages;
    for (qsizetype i = 0; i < objects.size() && job.go(0); ++i)
        if (const auto* p = objects[i]->as<PdfPageData>(); p && originals.usable(*p, job.assets)) pages.insert(i);
    QVector<Layer> layers = makeLayers(objects, area, pages);
    if (layers.isEmpty() || layers[0].kind != LayerKind::Normal) layers.prepend(Layer{LayerKind::Normal, {}});   // the background
    const bool simple = layers.size() == 1;

    // ---- Qt's part
    BoardPainter painter(job.services, job.assets, job.board, 0.02 * 0.75 / scale);
    painter.setVectorEmoji(job.textEmoji, job.emojiSvg);
    QByteArray layerFile;
    QBuffer memory(&layerFile);
    memory.open(QIODevice::WriteOnly);
    Output out(job, simple ? file : memory);
    {
        QPdfWriter writer(&out);
        writer.setTitle(job.board.title);
        writer.setCreator(QCoreApplication::applicationName());
        writer.setResolution(1200);        // only decides how finely positions are written
        writer.setPageLayout(QPageLayout(QPageSize(QSizeF(page), QPageSize::Point, QStringLiteral("Board"), QPageSize::ExactMatch),
                                         QPageLayout::Portrait, QMarginsF(), QPageLayout::Point));
        QPainter p;
        if (!p.begin(&writer)) return Text::tr("The PDF could not be created.");
        QTransform view = toPage;
        view *= QTransform::fromScale(writer.width() / double(page.width()), writer.height() / double(page.height()));

        QVector<qsizetype> order;
        QVector<int> newPageAt;            // layer number at the position where it starts, otherwise -1
        int number = 0;
        for (qsizetype l = 0; l < layers.size(); ++l) {
            if (layers[l].kind == LayerKind::PdfPage) continue;
            layers[l].page = number++;
            for (qsizetype k = 0; k < layers[l].objects.size(); ++k) {
                order << layers[l].objects[k];
                newPageAt << (k == 0 ? int(l) : -1);
            }
        }
        p.setTransform(view);
        painter.background(p, area, job.options.pattern);
        inOrder<QPainterPath>(job, order.size(), 0.02, simple ? 0.99 : 0.7, [&](qsizetype i) { return painter.inkPath(*objects[order[i]]); },
            [&](qsizetype i, const QPainterPath& ink) {
                if (newPageAt[i] > 0) { writer.newPage(); p.setTransform(view); }
                const Object& o = *objects[order[i]];
                // Photos stay JPG; other pictures must not get JPG's smudges.
                const auto* picture = o.as<ImageData>();
                p.setRenderHint(QPainter::LosslessImageRendering, !picture || job.assets.mime(picture->asset) != QLatin1String("image/jpeg"));
                painter.draw(p, o, ink, false);
            });
        p.end();
    }
    if (job.cancelled || simple) return {};
    memory.close();

    // ---- PDFium's part, in short steps, because the canvas may be waiting for the same thread
    const char* const blend = isDark(job.board.style.background) ? "Lighten" : "Darken";
    auto& pdfium = PdfiumThread::instance();
    auto composer = std::make_unique<Composer>(std::move(layerFile), page);
    bool ok = pdfium.run([&] { return composer->begin(); }).result();
    for (qsizetype l = 0; ok && l < layers.size() && job.go(0.7 + 0.15 * double(l) / double(layers.size())); ++l) {
        const Layer& layer = layers[l];
        ok = pdfium.run([&] {
            if (layer.kind != LayerKind::PdfPage) return composer->addLayer(layer.page, layer.kind == LayerKind::Highlighter ? blend : nullptr);
            for (const qsizetype i : layer.objects) {
                const auto& d = *objects[i]->as<PdfPageData>();
                if (!composer->addOriginal(*originals.files.value(d.asset), d, worldTransform(*objects[i]) * toPage)) return false;
            }
            return true;
        }).result();
    }
    if (ok && !job.cancelled) ok = pdfium.run([&] { return composer->finish(job, file, 0.85); }).result();
    pdfium.run([&] { composer.reset(); }).waitForFinished();
    return ok || job.cancelled ? QString() : Text::tr("The PDF could not be put together.");
}

}  // namespace wb::exporting
