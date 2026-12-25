#include "PictureCache.h"

namespace wb::content {

std::optional<PictureCache::Best> PictureCache::whole(const QByteArray& c, int level) {
    const QMutexLocker lock(&m_mutex);
    const auto it = m_entries.find(c);
    if (it == m_entries.end()) return {};
    Entry* best = nullptr;
    for (Entry& e : *it) {
        if (e.region) continue;
        if (!best || (best->level < level ? e.level > best->level : e.level >= level && e.level < best->level)) best = &e;
    }
    if (!best) return {};
    best->used = ++m_clock;
    return Best{best->image, best->level};
}

std::optional<QImage> PictureCache::region(const QByteArray& c, const Region& r) {
    const QMutexLocker lock(&m_mutex);
    const auto it = m_entries.find(c);
    if (it != m_entries.end())
        for (Entry& e : *it) if (e.region && *e.region == r) { e.used = ++m_clock; return e.image; }
    return {};
}

std::optional<std::pair<QImage, QRectF>> PictureCache::around(const QByteArray& c, const QRectF& part) {
    const QMutexLocker lock(&m_mutex);
    const auto it = m_entries.find(c);
    if (it == m_entries.end()) return {};
    constexpr QRectF All(0, 0, 1, 1);
    const QRectF needed = part & All;
    Entry* best = nullptr;
    double density = 0;
    for (Entry& e : *it) {
        const QRectF area = e.region ? e.region->part : All;
        if (!area.contains(needed)) continue;
        const double d = e.image.width() / area.width();
        if (d > density) { density = d; best = &e; }
    }
    if (!best) return {};
    best->used = ++m_clock;
    return std::pair(best->image, best->region ? best->region->part : All);
}

void PictureCache::addWhole(const QByteArray& c, int level, const QImage& i) { add(c, {i, level, {}, 0}); }
void PictureCache::addRegion(const QByteArray& c, const Region& r, const QImage& i) { add(c, {i, 0, r, 0}); }

void PictureCache::add(const QByteArray& c, Entry e) {
    const QMutexLocker lock(&m_mutex);
    auto& list = m_entries[c];
    for (Entry& old : list)
        if (old.region == e.region && old.level == e.level) {
            m_bytes += e.image.sizeInBytes() - old.image.sizeInBytes();
            old.image = e.image;
            old.used = ++m_clock;
            return;
        }
    m_bytes += e.image.sizeInBytes();
    e.used = ++m_clock;
    list.append(std::move(e));
    while (m_bytes > Limit) {
        auto oldest = m_entries.end();
        qsizetype index = 0;
        quint64 time = m_clock;            // never the new one
        for (auto it = m_entries.begin(); it != m_entries.end(); ++it)
            for (qsizetype k = 0; k < it->size(); ++k)
                if ((*it)[k].used < time) { time = (*it)[k].used; oldest = it; index = k; }
        if (oldest == m_entries.end()) break;
        m_bytes -= (*oldest)[index].image.sizeInBytes();
        oldest->removeAt(index);
        if (oldest->isEmpty()) m_entries.erase(oldest);
    }
    m_most = std::max(m_most, m_bytes);
}

void PictureCache::clear(const std::function<bool(const QByteArray&)>& which) {
    const QMutexLocker lock(&m_mutex);
    for (auto it = m_entries.begin(); it != m_entries.end();) {
        if (!which(it.key())) { ++it; continue; }
        for (const Entry& e : *it) m_bytes -= e.image.sizeInBytes();
        it = m_entries.erase(it);
    }
}

}  // namespace wb::content
