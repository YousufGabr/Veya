#include "PdfReader.h"
#include <cmath>
#include <deque>
#include <fpdf_formfill.h>
#include <fpdf_save.h>
#include <fpdfview.h>

namespace wb::content {
namespace {
constexpr double UnitsPerPoint = 96.0 / 72.0;
constexpr size_t MaxOpen = 4;

struct Open {
    QByteArray data;           // PDFium reads from it as long as the file is open
    FPDF_DOCUMENT doc = nullptr;
    explicit Open(QByteArray d, const QByteArray& password = {}) : data(std::move(d)) {
        doc = FPDF_LoadMemDocument64(data.constData(), size_t(data.size()), password.isEmpty() ? nullptr : password.constData());
    }
    ~Open() { if (doc) FPDF_CloseDocument(doc); }
    Open(const Open&) = delete;
};
PdfProblem lastProblem() {
    switch (FPDF_GetLastError()) {
    case FPDF_ERR_PASSWORD: return PdfProblem::Password;
    case FPDF_ERR_SECURITY: return PdfProblem::Unsupported;
    default: return PdfProblem::Damaged;
    }
}
// PDFs from version 1.7 on expect UTF-8, older ones Latin 1.
std::unique_ptr<Open> open(const QByteArray& data, const QByteArray& password, PdfProblem& problem) {
    auto o = std::make_unique<Open>(data, password);
    if (!o->doc && FPDF_GetLastError() == FPDF_ERR_PASSWORD && !password.isEmpty())
        o = std::make_unique<Open>(data, QString::fromUtf8(password).toLatin1());
    problem = o->doc ? PdfProblem::None : lastProblem();
    if (o->doc && FPDF_GetPageCount(o->doc) < 1) problem = PdfProblem::Damaged;
    if (problem != PdfProblem::None) return nullptr;
    return o;
}
struct Output : FPDF_FILEWRITE { QByteArray data; };
QByteArray unlocked(FPDF_DOCUMENT doc) {
    Output o;
    o.version = 1;
    o.WriteBlock = [](FPDF_FILEWRITE* self, const void* d, unsigned long n) {
        static_cast<Output*>(self)->data.append(static_cast<const char*>(d), qsizetype(n));
        return 1;
    };
    return FPDF_SaveAsCopy(doc, &o, FPDF_REMOVE_SECURITY) ? o.data : QByteArray();
}

struct Shown {                 // an open file with its form fields and the page used last
    std::unique_ptr<Open> file;
    FPDF_FORMFILLINFO info{};
    FPDF_FORMHANDLE form = nullptr;
    FPDF_PAGE page = nullptr;
    int number = -1;
    explicit Shown(std::unique_ptr<Open> f) : file(std::move(f)) {
        info.version = 1;
        info.FFI_Invalidate = [](FPDF_FORMFILLINFO*, FPDF_PAGE, double, double, double, double) {};
        info.FFI_OutputSelectedRect = [](FPDF_FORMFILLINFO*, FPDF_PAGE, double, double, double, double) {};
        info.FFI_SetCursor = [](FPDF_FORMFILLINFO*, int) {};
        info.FFI_SetTimer = [](FPDF_FORMFILLINFO*, int, TimerCallback) { return 0; };
        info.FFI_KillTimer = [](FPDF_FORMFILLINFO*, int) {};
        info.FFI_GetLocalTime = [](FPDF_FORMFILLINFO*) { return FPDF_SYSTEMTIME{}; };
        info.FFI_GetPage = [](FPDF_FORMFILLINFO*, FPDF_DOCUMENT, int) -> FPDF_PAGE { return nullptr; };
        info.FFI_GetCurrentPage = [](FPDF_FORMFILLINFO*, FPDF_DOCUMENT) -> FPDF_PAGE { return nullptr; };
        info.FFI_GetRotation = [](FPDF_FORMFILLINFO*, FPDF_PAGE) { return 0; };
        info.FFI_ExecuteNamedAction = [](FPDF_FORMFILLINFO*, FPDF_BYTESTRING) {};
        info.FFI_SetTextFieldFocus = [](FPDF_FORMFILLINFO*, FPDF_WIDESTRING, FPDF_DWORD, FPDF_BOOL) {};
        info.FFI_DoURIAction = [](FPDF_FORMFILLINFO*, FPDF_BYTESTRING) {};
        info.FFI_DoGoToAction = [](FPDF_FORMFILLINFO*, int, int, float*, int) {};
        form = FPDFDOC_InitFormFillEnvironment(file->doc, &info);
        if (form) FPDF_SetFormFieldHighlightAlpha(form, 0);
    }
    ~Shown() {
        setPage(-1);
        if (form) FPDFDOC_ExitFormFillEnvironment(form);
    }
    void setPage(int n) {
        if (n == number) return;
        if (page) {
            if (form) FORM_OnBeforeClosePage(page, form);
            FPDF_ClosePage(page);
        }
        number = n;
        page = n < 0 ? nullptr : FPDF_LoadPage(file->doc, n);
        if (page && form) FORM_OnAfterLoadPage(page, form);
    }
};
}  // namespace

QFuture<PdfInfo> pdfInfo(QByteArray data, QByteArray password) {
    return PdfiumThread::instance().run([data, password] {
        PdfInfo i;
        if (const auto o = open(data, password, i.problem)) i.pages = FPDF_GetPageCount(o->doc);
        return i;
    });
}

QFuture<PdfPages> pdfPages(QByteArray data, QByteArray password, QVector<int> pages) {
    return PdfiumThread::instance().run([data, password, pages] {
        PdfPages r;
        const auto o = open(data, password, r.problem);
        if (!o) return r;
        const int count = FPDF_GetPageCount(o->doc);
        for (int n : pages) {
            FS_SIZEF s{};
            if (n < 0 || n >= count || !FPDF_GetPageSizeByIndexF(o->doc, n, &s) || !(s.width > 0.1f && s.height > 0.1f && s.width < 1e6f && s.height < 1e6f)) {
                r.problem = PdfProblem::Damaged;
                return r;
            }
            r.sizes << QSizeF(s.width, s.height) * UnitsPerPoint;
        }
        r.data = data;
        // Only files that do not open by themselves are changed.
        if (!password.isEmpty() && !Open(data).doc) {
            r.data = unlocked(o->doc);
            const Open check(r.data);
            if (!check.doc || FPDF_GetPageCount(check.doc) != count) r.problem = PdfProblem::Damaged;
        }
        return r;
    });
}

struct PdfReader::Private {    // used on the PDFium thread only
    std::deque<std::pair<AssetHash, std::unique_ptr<Shown>>> files;  // used last = first

    Shown* file(const AssetHash& h, const std::function<QByteArray()>& load) {
        for (auto it = files.begin(); it != files.end(); ++it)
            if (it->first == h) {
                auto f = std::move(*it);
                files.erase(it);
                files.push_front(std::move(f));
                return files.front().second.get();
            }
        const QByteArray data = load();
        if (data.isEmpty()) return nullptr;
        PdfProblem p;
        auto o = open(data, {}, p);
        if (!o) return nullptr;
        files.emplace_front(h, std::make_unique<Shown>(std::move(o)));
        if (files.size() > MaxOpen) files.pop_back();
        return files.front().second.get();
    }
    QImage draw(const AssetHash& h, int number, QRectF part, const std::function<QSize(QSizeF)>& sizeFor, const std::function<QByteArray()>& load) {
        Shown* f = file(h, load);
        if (!f || number < 0 || number >= FPDF_GetPageCount(f->file->doc)) return {};
        f->setPage(number);
        if (!f->page) return {};
        const double w = FPDF_GetPageWidthF(f->page), height = FPDF_GetPageHeightF(f->page);
        const QSize px = sizeFor(QSizeF(w, height));
        if (px.isEmpty() || part.isEmpty() || !(w > 0 && height > 0)) return {};
        const double sx = px.width() / (part.width() * w), sy = px.height() / (part.height() * height);
        const QRectF paper(-part.x() * w * sx, -part.y() * height * sy, w * sx, height * sy);
        const QRect all(QPoint(), px), inside = paper.toRect() & all;
        QImage i(px, inside == all ? QImage::Format_RGB32 : QImage::Format_ARGB32_Premultiplied);
        if (i.isNull()) return {};
        i.fill(inside == all ? Qt::white : Qt::transparent);
        if (inside.isEmpty()) return i;
        // Always opaque under the page, so that PDFium never mixes with transparency.
        FPDF_BITMAP b = FPDFBitmap_CreateEx(px.width(), px.height(), FPDFBitmap_BGRx, i.bits(), int(i.bytesPerLine()));
        if (!b) return {};
        FPDFBitmap_FillRect(b, inside.x(), inside.y(), inside.width(), inside.height(), 0xffffffff);
        const FS_MATRIX m{float(sx), 0, 0, float(sy), float(paper.x()), float(paper.y())};
        const FS_RECTF clip{float(inside.left()), float(inside.top()), float(inside.right() + 1), float(inside.bottom() + 1)};
        FPDF_RenderPageBitmapWithMatrix(b, f->page, &m, &clip, FPDF_ANNOT);
        const QRect r = paper.toRect();
        if (f->form) FPDF_FFLDraw(f->form, b, f->page, r.x(), r.y(), r.width(), r.height(), 0, FPDF_ANNOT);
        FPDFBitmap_Destroy(b);
        // PDFium leaves the fourth byte undefined.
        for (int y = inside.top(); y <= inside.bottom(); ++y) {
            auto* line = reinterpret_cast<QRgb*>(i.scanLine(y));
            for (int x = inside.left(); x <= inside.right(); ++x) line[x] |= 0xff000000;
        }
        return i;
    }
};

PdfReader::PdfReader() : d(std::make_shared<Private>()) {}
PdfReader::~PdfReader() { closeAll(); }
void PdfReader::closeAll() { PdfiumThread::instance().post([d = d] { d->files.clear(); }); }

void PdfReader::draw(const AssetHash& h, int page, QRectF part, QSize pixels, std::function<QByteArray()> load, std::function<void(QImage)> done) {
    PdfiumThread::instance().post([d = d, h, page, part, pixels, load = std::move(load), done = std::move(done)] {
        done(d->draw(h, page, part, [&](QSizeF) { return pixels; }, load));
    });
}
QImage PdfReader::drawNow(const AssetHash& h, int page, QRectF part, std::function<QSize(QSizeF)> sizeFor, std::function<QByteArray()> load) {
    auto& t = PdfiumThread::instance();
    if (t.isCurrent()) return d->draw(h, page, part, sizeFor, load);
    return t.run([&] { return d->draw(h, page, part, sizeFor, load); }).result();
}

}  // namespace wb::content
