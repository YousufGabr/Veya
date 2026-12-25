#include "ContentImport.h"
#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QPromise>
#include <QQuickItem>
#include <QtConcurrentMap>
#include <cmath>
#include <numeric>

namespace wb::content {
namespace {
struct FileData { QByteArray data; QString error; };
FileData readFile(const QString& path) {
    const QFileInfo info(path);
    if (!info.exists()) return {{}, ContentImport::tr("The file does not exist.")};
    if (!info.isFile()) return {{}, ContentImport::tr("This is not a file.")};
    if (info.size() > MaxFileBytes) return {{}, ContentImport::tr("The file is larger than 100 MB.")};
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {{}, ContentImport::tr("The file cannot be opened.")};
    QByteArray d = f.read(MaxFileBytes + 1);
    if (d.size() > MaxFileBytes) return {{}, ContentImport::tr("The file is larger than 100 MB.")};
    return {std::move(d), {}};
}
}  // namespace

ContentImport::ContentImport() {
    m_pool.setMaxThreadCount(3);
    m_waiting.setMaxThreadCount(2);      // these mostly wait for m_pool or PDFium
    for (auto* p : {&m_pool, &m_waiting}) p->setThreadPriority(QThread::LowPriority);
}
ContentImport::~ContentImport() {
    if (m_store) m_store->close();
    m_waiting.waitForDone();
    m_pool.waitForDone();
}

void ContentImport::setContext(ToolContext* c) {
    if (m_store) m_store->close();       // work in progress ends without a result
    m_store.reset();
    m_places.clear();
    m_context = c;
    if (c) m_store = std::make_shared<StoreUse>(c->session.assets());
}

bool ContentImport::ready() {
    if (!m_context) return false;
    if (m_context->session.readOnly()) { emit failed(tr("This board is read-only.")); return false; }
    return true;
}

// Runs work(store) on a thread, then done(result) here, unless the board was closed meanwhile.
template <class F, class D> void ContentImport::inBackground(F work, D done) {
    m_waiting.start([this, store = m_store, work = std::move(work), done = std::move(done)]() mutable {
        auto result = std::make_shared<decltype(work(*store))>(work(*store));
        QMetaObject::invokeMethod(this, [this, store, result, done = std::move(done)] {
            if (m_store == store) done(*result);
        }, Qt::QueuedConnection);
    });
}

QString ContentImport::pdfError(PdfProblem p) {
    switch (p) {
    case PdfProblem::None: return {};
    case PdfProblem::Password: return tr("The password is not correct.");
    case PdfProblem::Unsupported: return tr("This PDF is protected in a way that is not supported.");
    default: return tr("The file is damaged.");
    }
}

ContentImport::Loaded ContentImport::store(const QByteArray& data, StoreUse& s) {
    Loaded l;
    auto info = inspect(data);
    if (!info) { l.error = info.error; return l; }
    l.info = *info.value;
    l.asset = s.put(data, mimeOf(l.info.format));
    if (l.asset.isEmpty()) l.error = tr("The picture could not be saved.");
    return l;
}
ContentImport::Loaded ContentImport::load(const QString& path, StoreUse& s) {
    if (s.closed()) return {};
    const FileData f = readFile(path);
    Loaded l;
    if (!f.error.isEmpty()) l.error = f.error;
    else if (formatOf(f.data) == Format::Pdf || (path.endsWith(u".pdf", Qt::CaseInsensitive) && formatOf(f.data) == Format::Unknown)) {
        const PdfInfo i = pdfInfo(f.data, {}).result();
        if (i.problem == PdfProblem::None || i.problem == PdfProblem::Password) {
            l.pdfPages = i.pages;
            l.needsPassword = i.problem == PdfProblem::Password;
        } else l.error = pdfError(i.problem);
    } else l = store(f.data, s);
    l.path = path;
    return l;
}

void ContentImport::addFiles(const QStringList& files, QPointF at) {
    if (files.isEmpty() || !ready()) return;
    inBackground([this, files](StoreUse& s) {
        return QtConcurrent::blockingMapped<QVector<Loaded>>(&m_pool, files, [&s](const QString& f) { return load(f, s); });
    }, [this, at](const QVector<Loaded>& all) {
        QVector<Loaded> pictures, bad;
        for (const auto& l : all) {
            if (!l.error.isEmpty()) bad << l;
            else if (l.pdfPages < 0) pictures << l;
        }
        place(pictures, at);
        report(bad);
        for (const auto& l : all) {
            if (!l.error.isEmpty() || l.pdfPages < 0) continue;
            m_places.insert(l.path, at);
            emit pdfNeedsChoice(l.path, l.pdfPages, l.needsPassword);
        }
    });
}

void ContentImport::report(const QVector<Loaded>& bad) {
    if (bad.isEmpty()) return;
    QStringList lines;
    for (const auto& l : bad.first(std::min<qsizetype>(3, bad.size())))
        lines << (l.path.isEmpty() ? l.error : tr("%1: %2").arg(QFileInfo(l.path).fileName(), l.error));
    if (bad.size() > 3) lines << tr("%1 more could not be added.").arg(bad.size() - 3);
    emit failed(lines.join(u'\n'));
}

// Side by side around "at"; more than five go into several rows. One undo step.
void ContentImport::place(const QVector<Loaded>& list, QPointF at) {
    if (list.isEmpty()) return;
    const double zoom = std::max(m_context->canvas.view().zoom, MinZoom);
    const QQuickItem* item = m_context->canvas.item();
    const QSizeF most = item && item->width() > 0 && item->height() > 0 ? QSizeF(item->width(), item->height()) * (0.6 / zoom) : QSizeF(1e6, 1e6);
    QVector<QSizeF> sizes;
    for (const auto& l : list) {
        QSizeF s = l.info.size;
        s *= std::min({1.0, most.width() / s.width(), most.height() / s.height()});
        if (const double side = std::max(s.width(), s.height()); side < MinObjectSize) s *= MinObjectSize / side;
        sizes << s;
    }
    const int n = int(list.size()), columns = n <= 5 ? n : int(std::ceil(std::sqrt(n)));
    struct Row { double width = 0, height = 0; };
    QVector<Row> rows((n + columns - 1) / columns);
    for (int i = 0; i < n; ++i) {
        Row& r = rows[i / columns];
        r.width += sizes[i].width() + (i % columns ? Gap : 0);
        r.height = std::max(r.height, sizes[i].height());
    }
    double y = at.y() - (std::accumulate(rows.begin(), rows.end(), 0.0, [](double a, const Row& r) { return a + r.height; }) + Gap * (rows.size() - 1)) / 2;
    double x = 0;
    Command c{n == 1 ? tr("Add image") : tr("Add images"), {}, {}, {}};
    QVector<ObjectId> ids;
    for (int i = 0; i < n; ++i) {
        const Row& r = rows[i / columns];
        if (i % columns == 0) { if (i) y += rows[i / columns - 1].height + Gap; x = at.x() - r.width / 2; }
        Object o;
        o.origin = {x + sizes[i].width() / 2, y + r.height / 2};
        o.data = ImageData{list[i].asset, sizes[i], list[i].info.pixels};
        x += sizes[i].width() + Gap;
        const ObjectPtr p = makeObject(std::move(o));
        ids << p->id;
        c.changes << Change{nullptr, p};
    }
    m_context->session.document().apply(std::move(c));
    emit added(ids);
}

void ContentImport::addImage(const QImage& image, QPointF at) {
    if (image.isNull() || !ready()) return;
    if (qint64(image.width()) * image.height() > MaxPixels) { emit failed(tr("The picture has more than 200 megapixels.")); return; }
    inBackground([image](StoreUse& s) {
        QByteArray data;
        QBuffer b(&data);
        Loaded l;
        if (!b.open(QIODevice::WriteOnly) || !image.save(&b, "PNG")) l.error = tr("The picture could not be saved.");
        else l = store(data, s);
        return l;
    }, [this, at](const Loaded& l) { if (l.error.isEmpty()) place({l}, at); else report({l}); });
}

QPointF ContentImport::placeFor(const QString& path) const {
    const auto it = m_places.find(path);
    if (it != m_places.end()) return *it;
    return m_context ? m_context->canvas.view().center : QPointF();
}

void ContentImport::unlock(const QString& path, const QString& password, std::function<void(int, QString)> done) {
    if (!m_context) return;
    struct Answer { PdfInfo info; QString error; };
    inBackground([path, password](StoreUse&) {
        const FileData f = readFile(path);
        if (!f.error.isEmpty()) return Answer{{}, f.error};
        const PdfInfo i = pdfInfo(f.data, password.toUtf8()).result();
        return Answer{i, pdfError(i.problem)};
    }, [done = std::move(done)](const Answer& a) { done(a.info.pages, a.error); });
}

// Pages below each other, the first one where the file was dropped. One undo step.
void ContentImport::addPdf(const QString& path, QVector<int> pages, const QString& password, QPointF at) {
    if (!ready()) return;
    struct Pdf { QString error; AssetHash asset; QVector<QSizeF> sizes; QVector<int> pages; };
    inBackground([path, pages, password](StoreUse& s) {
        Pdf r{{}, {}, {}, pages};
        const auto fail = [&](const QString& e) { r.error = tr("%1: %2").arg(QFileInfo(path).fileName(), e); return r; };
        const FileData f = readFile(path);
        if (!f.error.isEmpty()) return fail(f.error);
        if (r.pages.isEmpty()) {
            const PdfInfo i = pdfInfo(f.data, password.toUtf8()).result();
            if (i.problem != PdfProblem::None) return fail(pdfError(i.problem));
            r.pages.resize(i.pages);
            std::iota(r.pages.begin(), r.pages.end(), 0);
        }
        if (r.pages.size() > MaxPdfPages) return fail(tr("At most %1 pages can be added at once.").arg(MaxPdfPages));
        const PdfPages p = pdfPages(f.data, password.toUtf8(), r.pages).result();
        if (p.problem != PdfProblem::None) return fail(pdfError(p.problem));
        r.sizes = p.sizes;
        r.asset = s.put(p.data, mimeOf(Format::Pdf));
        if (r.asset.isEmpty()) return fail(tr("The file could not be saved."));
        return r;
    }, [this, at](const Pdf& r) {
        if (!r.error.isEmpty()) { emit failed(r.error); return; }
        Command c{r.pages.size() == 1 ? tr("Add PDF page") : tr("Add PDF pages"), {}, {}, {}};
        QVector<ObjectId> ids;
        double y = at.y() - r.sizes.first().height() / 2;
        for (qsizetype i = 0; i < r.pages.size(); ++i) {
            const QSizeF s = r.sizes[i];
            Object o;
            o.origin = {at.x(), y + s.height() / 2};
            o.data = PdfPageData{r.asset, r.pages[i], s};
            y += s.height() + Gap;
            const ObjectPtr p = makeObject(std::move(o));
            ids << p->id;
            c.changes << Change{nullptr, p};
        }
        m_context->session.document().apply(std::move(c));
        emit added(ids);
    });
}

}  // namespace wb::content
