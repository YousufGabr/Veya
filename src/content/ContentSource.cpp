#include "ContentSource.h"
#include "EmojiSet.h"
#include "Reading.h"
#include <QPaintEngine>
#include <QPainter>
#include <cmath>

namespace wb::content {
namespace {
constexpr int Threads = 3, NativeLevel = 100;
constexpr double CapPixels = 32e6, CapSide = 8192, PaintCapPixels = 64e6;
constexpr QRectF All(0, 0, 1, 1);

QSize capped(QSizeF s, double pixels = CapPixels, double side = CapSide) {
    const double f = std::min({1.0, std::sqrt(pixels / std::max(1.0, s.width() * s.height())), side / std::max({1.0, s.width(), s.height()})});
    return QSize(int(s.width() * f), int(s.height() * f)).expandedTo({1, 1});
}
// Where the whole picture lies when only "part" of it fills these pixels.
QRectF wholeRect(const QRectF& part, QSize px) {
    const double w = px.width() / part.width(), h = px.height() / part.height();
    return {-part.x() * w, -part.y() * h, w, h};
}
QImage cut(const QImage& from, const QRectF& has, const QRectF& part, QSize px, bool smooth) {
    if (from.isNull()) return {};
    QImage i(px, QImage::Format_ARGB32_Premultiplied);
    i.fill(Qt::transparent);
    QPainter p(&i);
    p.setRenderHint(QPainter::SmoothPixmapTransform, smooth);
    const QRectF whole = wholeRect(part, px);
    p.drawImage(QRectF(whole.x() + has.x() * whole.width(), whole.y() + has.y() * whole.height(), has.width() * whole.width(), has.height() * whole.height()), from);
    return i;
}
QImage placeholder(bool loading) {
    QImage i(128, 128, QImage::Format_ARGB32_Premultiplied);
    i.fill(Qt::transparent);
    QPainter p(&i);
    paintPlaceholder(p, i.rect(), loading);
    return i;
}
QImage drawSvg(const QByteArray& safe, QSize px, const QRectF& target, Qt::AspectRatioMode mode) {
    QImage i(px, QImage::Format_ARGB32_Premultiplied);
    i.fill(Qt::transparent);
    QPainter p(&i);
    return paintSvg(p, safe, target, mode) ? i : QImage();
}
}  // namespace

ContentSource::ContentSource() { m_pool.setMaxThreadCount(Threads); m_pool.setThreadPriority(QThread::LowPriority); }
ContentSource::~ContentSource() {
    m_queue.clear();
    { const QMutexLocker l(&m_storesMutex); for (const auto& s : std::as_const(m_stores)) s->close(); }
    m_pool.waitForDone();
    PdfiumThread::instance().run([] {}).waitForFinished();   // its jobs refer to this object
}

QByteArray ContentSource::emojiSvg(const QString& code) const { return EmojiSet::svg(code); }

ContentSource::What ContentSource::describe(const Object& o, IAssetStore& store) {
    What w;
    w.type = o.type();
    if (const auto* e = o.as<EmojiData>()) {
        w.emoji = e->code; w.size = {1, 1}; w.vector = true;
        w.key = "e" + e->code.toLatin1();
    } else if (const auto* i = o.as<ImageData>()) {
        w.asset = i->asset; w.size = i->size; w.pixels = i->pixels;
        w.key = "i" + i->asset;
        const QMutexLocker l(&m_storesMutex);
        auto it = m_svg.find(i->asset);
        if (it == m_svg.end()) {
            const QString mime = store.mime(i->asset);
            if (!mime.isEmpty()) it = m_svg.insert(i->asset, mime == u"image/svg+xml");  // otherwise not known yet
        }
        w.vector = it != m_svg.end() && *it;
        if (w.vector) w.size = QSizeF(w.pixels);
    } else if (const auto* p = o.as<PdfPageData>()) {
        w.asset = p->asset; w.page = p->page; w.size = p->size; w.vector = true;
        w.key = "p" + p->asset + QByteArray::number(p->page);
    }
    return w;
}

// Vector: 2 to this power is the longer side. Others: NativeLevel is the original, each step below halves it.
int ContentSource::levelFor(const What& w, QSize px) {
    if (w.vector) return std::clamp(int(std::ceil(std::log2(std::max(px.width(), px.height())) - 1e-6)), 5, 13);
    const double f = std::max(double(px.width()) / std::max(1, w.pixels.width()), double(px.height()) / std::max(1, w.pixels.height()));
    return NativeLevel - std::clamp(int(std::floor(std::log2(1 / f) + 1e-6)), 0, 20);
}
QSize ContentSource::sizeOf(const What& w, int level) {
    if (!w.vector) return capped(QSizeF(w.pixels) / std::pow(2.0, NativeLevel - level));
    const double side = std::max(w.size.width(), w.size.height());
    return side > 0 ? capped(w.size * (std::pow(2.0, level) / side)) : QSize(1, 1);
}

std::shared_ptr<StoreUse> ContentSource::use(IAssetStore& s) {
    const QMutexLocker l(&m_storesMutex);
    auto& u = m_stores[&s];
    if (!u) u = std::make_shared<StoreUse>(s);
    return u;
}

QImage ContentSource::picture(const Object& o, QSize pixels, QRectF region, IAssetStore& store) {
    const QRectF bounds = localBounds(o);
    if (bounds.isEmpty() || (o.type() != ObjectType::Emoji && o.type() != ObjectType::Image && o.type() != ObjectType::PdfPage)) return {};
    Job j;
    j.what = describe(o, store);
    const QSize px = pixels.expandedTo({1, 1});
    if (region.isEmpty() || region.contains(bounds)) {
        j.level = levelFor(j.what, px);
        const auto best = m_cache.whole(j.what.key, j.level);
        // A picture far larger than needed is shown too, but a smaller one is made, so that memory can be freed.
        if (best && best->level >= j.level && best->level < j.level + 2) { forget(o.id); return best->image; }
        j.store = use(store);
        want(o.id, std::move(j));
        return best ? best->image : QImage();
    }
    const QRectF part((region.x() - bounds.x()) / bounds.width(), (region.y() - bounds.y()) / bounds.height(),
                      region.width() / bounds.width(), region.height() / bounds.height());
    j.region = PictureCache::Region{part, capped(px)};
    if (const auto i = m_cache.region(j.what.key, *j.region)) { forget(o.id); return *i; }
    const auto near = m_cache.around(j.what.key, part);
    const QSize now = capped(j.region->pixels, 1e6);
    j.store = use(store);
    want(o.id, std::move(j));
    return near ? cut(near->first, near->second, part, now, true) : QImage();
}

// ---- jobs

void ContentSource::want(ObjectId id, Job j) {
    QByteArray key = j.what.key + '/' + QByteArray::number(quintptr(j.store.get())) + '/';
    if (j.region) {
        const QRectF& r = j.region->part;
        for (double v : {r.x(), r.y(), r.width(), r.height()}) key += QByteArray::number(v, 'g', 12) + ',';
        key += QByteArray::number(j.region->pixels.width()) + 'x' + QByteArray::number(j.region->pixels.height());
    } else key += QByteArray::number(j.level);
    if (m_wanted.value(id) != key) {
        forget(id);
        m_wanted.insert(id, key);
    }
    auto it = m_jobs.find(key);
    if (it == m_jobs.end()) it = m_jobs.insert(key, std::move(j));
    it->waiting.insert(id);
    if (!it->running) {
        if (it->order) m_queue.erase(it->order);
        it->order = ++m_order;
        m_queue[it->order] = key;
        pump();
    }
}

void ContentSource::forget(ObjectId id) {
    const QByteArray key = m_wanted.take(id);
    if (key.isEmpty()) return;
    const auto it = m_jobs.find(key);
    if (it == m_jobs.end()) return;
    it->waiting.remove(id);
    if (it->waiting.isEmpty() && !it->running) { m_queue.erase(it->order); m_jobs.erase(it); }
}

void ContentSource::pump() {
    for (auto it = m_queue.end(); it != m_queue.begin() && (m_running < Threads || !m_runningPdf);) {
        --it;
        const QByteArray key = it->second;
        Job& j = m_jobs[key];
        const bool pdf = j.what.type == ObjectType::PdfPage;
        if (pdf ? m_runningPdf > 0 : m_running >= Threads) continue;
        if (std::all_of(j.waiting.begin(), j.waiting.end(), [&](ObjectId id) { return m_busy.contains(id); })) continue;
        it = m_queue.erase(it);
        start(key, j);
    }
}

void ContentSource::start(const QByteArray& key, Job& j) {
    j.running = true;
    j.started = j.waiting;
    for (ObjectId id : std::as_const(j.started)) ++m_busy[id];
    ++m_started;
    if (j.what.type != ObjectType::PdfPage) {
        ++m_running;
        m_pool.start([this, key, j] { work(j); done(key); });
        return;
    }
    ++m_runningPdf;
    const What w = j.what;
    const auto store = j.store;
    const auto region = j.region;
    const int level = j.level;
    const quint64 was = changes(w);
    m_pdf.draw(w.asset, w.page, region ? region->part : All, region ? region->pixels : sizeOf(w, level),
               [store, w] { return store->get(w.asset); }, [this, key, store, w, region, level, was](QImage i) {
        if (i.isNull()) i = standIn(w, *store);
        keep(w, was, *store, [&] { if (region) m_cache.addRegion(w.key, *region, i); else m_cache.addWhole(w.key, level, i); });
        done(key);
    });
}
void ContentSource::done(const QByteArray& key) {
    QMetaObject::invokeMethod(this, [this, key] { finished(key); }, Qt::QueuedConnection);
}
void ContentSource::finished(const QByteArray& key) {
    const Job j = m_jobs.take(key);
    --(j.what.type == ObjectType::PdfPage ? m_runningPdf : m_running);
    for (ObjectId id : j.started) if (auto b = m_busy.find(id); b != m_busy.end() && --*b <= 0) m_busy.erase(b);
    for (ObjectId id : j.waiting) if (m_wanted.value(id) == key) m_wanted.remove(id);
    pump();
    if (!j.store->closed()) for (ObjectId id : j.started + j.waiting) emit ready(id);
}

quint64 ContentSource::changes(const What& w) const {
    const QMutexLocker l(&m_changedMutex);
    return m_changed.value(w.asset);
}
void ContentSource::keep(const What& w, quint64 was, StoreUse& store, const std::function<void()>& add) {
    if (drop(store, w)) return;
    const QMutexLocker l(&m_changedMutex);
    if (m_changed.value(w.asset) == was) add();
}
QImage ContentSource::standIn(const What& w, StoreUse& store) {
    return placeholder(w.type != ObjectType::Emoji && store.pending(w.asset));
}
void ContentSource::assetChanged(const AssetHash& h) {
    {
        const QMutexLocker l(&m_changedMutex);
        ++m_changed[h];
        m_cache.clear([&](const QByteArray& key) { return key.startsWith("i" + h) || key.startsWith("p" + h); });
    }
    const QMutexLocker l(&m_storesMutex);
    m_svg.remove(h);
}

QImage ContentSource::make(const What& w, int level, StoreUse& store) {
    const quint64 was = changes(w);
    const auto best = m_cache.whole(w.key, level);
    if (best && best->level == level) return best->image;
    QImage i;
    const QSize size = sizeOf(w, level);
    if (w.type == ObjectType::Emoji) i = drawSvg(EmojiSet::svg(w.emoji), size, QRectF(QPointF(), QSizeF(size)), Qt::KeepAspectRatio);
    else if (best && best->level > level && !w.vector) i = best->image.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    else i = decode(store.get(w.asset), size);
    if (i.isNull()) i = standIn(w, store);
    keep(w, was, store, [&] { m_cache.addWhole(w.key, level, i); });
    return i;
}

void ContentSource::work(const Job& j) {
    if (drop(*j.store, j.what)) return;
    if (!j.region) { make(j.what, j.level, *j.store); return; }
    const quint64 was = changes(j.what);
    const auto& [part, px] = *j.region;
    const QRectF whole = wholeRect(part, px);
    QImage i;
    if (j.what.vector) {
        const QByteArray svg = j.what.type == ObjectType::Emoji ? EmojiSet::svg(j.what.emoji) : safeSvg(j.store->get(j.what.asset));
        i = drawSvg(svg, px, whole, j.what.type == ObjectType::Emoji ? Qt::KeepAspectRatio : Qt::IgnoreAspectRatio);
    } else {
        const int level = levelFor(j.what, capped(whole.size(), 1e12, 1e6));
        const QSizeF full = QSizeF(j.what.pixels) / std::pow(2.0, NativeLevel - level);
        // Very large photos do not fit into memory as a whole at their original resolution.
        const bool tooLarge = capped(full) != capped(full, 1e12, 1e6);
        i = cut(tooLarge ? decode(j.store->get(j.what.asset), capped(full, 1e12, 1e6)) : make(j.what, level, *j.store), All, part, px, true);
    }
    if (i.isNull()) i = cut(standIn(j.what, *j.store), All, part, px, true);
    keep(j.what, was, *j.store, [&] { m_cache.addRegion(j.what.key, *j.region, i); });
}

void ContentSource::release(IAssetStore& s) {
    std::shared_ptr<StoreUse> u;
    bool last;
    {
        const QMutexLocker l(&m_storesMutex);
        u = m_stores.take(&s);
        last = m_stores.isEmpty();
        if (last) m_svg.clear();
    }
    if (u) {
        u->close();
        for (auto it = m_jobs.begin(); it != m_jobs.end();) {
            if (it->store != u) { ++it; continue; }
            for (ObjectId id : std::as_const(it->waiting)) m_wanted.remove(id);
            it->waiting.clear();
            if (it->running) { ++it; continue; }
            m_queue.erase(it->order);
            it = m_jobs.erase(it);
        }
    }
    if (last) {
        m_cache.clear([](const QByteArray& key) { return !key.startsWith('e'); });
        const QMutexLocker l(&m_changedMutex);
        m_changed.clear();
        m_pdf.closeAll();
    }
}

// ---- painting

void ContentSource::paint(QPainter& p, const Object& o, IAssetStore& store) {
    const QRectF r = localBounds(o);
    if (r.isEmpty()) return;
    const What w = describe(o, store);
    if (w.type == ObjectType::Emoji) {
        if (!paintSvg(p, EmojiSet::svg(w.emoji), r, Qt::KeepAspectRatio)) paintPlaceholder(p, r);
        return;
    }
    if (w.type != ObjectType::Image && w.type != ObjectType::PdfPage) return;
    const auto files = use(store);
    const quint64 was = changes(w);
    if (w.type == ObjectType::Image && w.vector) {
        if (!paintSvg(p, safeSvg(files->get(w.asset)), r)) paintPlaceholder(p, r);
        return;
    }
    // On pixels, no more detail is needed than they can show. Other devices get everything.
    const bool pixels = p.paintEngine() && p.paintEngine()->type() == QPaintEngine::Raster;
    const QTransform t = p.deviceTransform();
    const QSizeF shown(r.width() * std::hypot(t.m11(), t.m12()), r.height() * std::hypot(t.m21(), t.m22()));
    QImage i;
    QRectF target = r;
    if (w.type == ObjectType::Image) {
        i = pixels ? make(w, levelFor(w, QSizeF(std::min(shown.width(), 1e6), std::min(shown.height(), 1e6)).toSize().expandedTo({1, 1})), *files)
                   : decode(files->get(w.asset), w.pixels);
    } else {
        QRectF part = All;
        QSize px;
        if (pixels) {
            bool ok = false;
            const QTransform back = t.inverted(&ok);
            if (!ok) return;
            const QRectF visible = back.mapRect(QRectF(-2, -2, p.device()->width() + 4, p.device()->height() + 4)) & r;
            if (visible.isEmpty()) return;
            if (shown.width() * shown.height() > 4e6 && visible.width() * visible.height() < 0.5 * r.width() * r.height()) {
                target = visible;
                part = {(visible.x() - r.x()) / r.width(), (visible.y() - r.y()) / r.height(), visible.width() / r.width(), visible.height() / r.height()};
            }
            px = capped({std::ceil(shown.width() * part.width()), std::ceil(shown.height() * part.height())}, PaintCapPixels, 32000);
        }
        const PictureCache::Region region{part, px};
        if (pixels) i = m_cache.region(w.key, region).value_or(QImage());
        if (i.isNull()) {
            i = m_pdf.drawNow(w.asset, w.page, part, [&](QSizeF points) { return pixels ? px : capped(points * (300 / 72.0), PaintCapPixels, 32000); },
                              [&] { return files->get(w.asset); });
            if (pixels && !i.isNull()) keep(w, was, *files, [&] { m_cache.addRegion(w.key, region, i); });
        }
    }
    if (i.isNull()) { paintPlaceholder(p, r); return; }
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(target, i);
    p.restore();
}

}  // namespace wb::content
