#include "Pictures.h"
#include <algorithm>
#include <cmath>

namespace wb::render {
namespace {
constexpr double WholeSide = 2048;      // larger pictures are fetched only where they are visible
struct Choice { QSize whole, region; QRectF rect; qint64 bytes() const { return 4ll * whole.width() * whole.height() + 4ll * region.width() * region.height(); } };

Choice choose(const Pictures::Wanted& w, int coarser) {
    const Object& o = *w.object;
    const QRectF box = localBounds(o);
    Choice c;
    if (box.width() <= 0 || box.height() <= 0) return c;
    double level = std::exp2(std::ceil(std::log2(std::max(w.scale, 1e-4)) - 0.01) - coarser);     // steps of a factor of two
    if (const auto* i = o.as<ImageData>(); i && i->pixels.width() > 0)                            // never more than there is
        level = std::min(level, std::max(i->pixels.width() / box.width(), i->pixels.height() / box.height()));
    const double side = std::max(box.width(), box.height());
    const auto size = [](QSizeF s) { return QSize(std::max(1, int(std::ceil(s.width() - 1e-6))), std::max(1, int(std::ceil(s.height() - 1e-6)))); };
    c.whole = size(box.size() * std::min(level, WholeSide / side));
    if (side * level <= WholeSide * 1.001 || o.as<EmojiData>()) return c;
    const QRectF seen = w.visible.intersected(box);
    if (seen.isEmpty()) return c;
    // Fixed steps, so that small movements do not ask again.
    const double step = 512 / level;
    const double x0 = std::max(box.left(), box.left() + std::floor((seen.left() - box.left()) / step - 0.25) * step);
    const double y0 = std::max(box.top(), box.top() + std::floor((seen.top() - box.top()) / step - 0.25) * step);
    const double x1 = std::min(box.right(), box.left() + std::ceil((seen.right() - box.left()) / step + 0.25) * step);
    const double y1 = std::min(box.bottom(), box.top() + std::ceil((seen.bottom() - box.top()) / step + 0.25) * step);
    c.rect = {x0, y0, x1 - x0, y1 - y0};
    // The content module never makes more than 8192 pixels per side and 32 megapixels.
    c.region = size(c.rect.size() * std::min({level, 8000 / std::max(c.rect.width(), c.rect.height()), std::sqrt(30e6 / (c.rect.width() * c.rect.height()))}));
    return c;
}
}  // namespace

TexturePtr Pictures::make(const QImage& i) const {
    if (i.isNull()) return nullptr;
    auto t = std::make_shared<Texture2D>(m_grave);
    t->image = i.format() == QImage::Format_ARGB32_Premultiplied || i.format() == QImage::Format_RGB32 ? i : i.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    t->bytes = i.width() * 4ll * i.height() * 4 / 3;
    return t;
}
Pictures::Shown Pictures::shown(const ObjectId& id) const {
    const auto it = m_items.constFind(id);
    return it == m_items.constEnd() ? Shown{} : Shown{it->whole, it->region, it->regionRect};
}
bool Pictures::ready(const ObjectId& id) {
    const auto it = m_items.find(id);
    if (it == m_items.end()) return false;
    it->stale = true;
    return true;
}
void Pictures::lost() {
    m_items.removeIf([](const auto& p) { return (p->whole && p->whole->uploaded) || (p->region && p->region->uploaded); });
}
qint64 Pictures::bytes() const { qint64 b = 0; for (const auto& i : m_items) b += i.bytes(); return b; }

void Pictures::refresh(const QVector<Wanted>& wanted, IContentSource& source, IAssetStore& assets) {
    ++m_round;
    int coarser = 0;                                         // sharpness is reduced when everything together is too large
    for (; coarser < 6; ++coarser) {
        qint64 sum = 0;
        for (const auto& w : wanted) sum += choose(w, coarser).bytes() * 4 / 3;
        if (sum <= Limit) break;
    }
    for (const auto& w : wanted) {
        const ObjectId id = w.object->id;
        const Choice c = choose(w, coarser);
        const bool stale = m_items.value(id).stale;
        {
            Item& i = m_items[id];
            i.used = m_round;
            i.stale = false;
        }
        if (c.whole.isEmpty()) continue;
        if (stale || m_items[id].wholeSize != c.whole) {
            m_items[id].wholeSize = c.whole;                 // before the call, which may answer with ready() at once
            if (auto t = make(source.picture(*w.object, c.whole, {}, assets))) m_items[id].whole = std::move(t);
        }
        if (c.region.isEmpty()) {
            Item& i = m_items[id];
            i.region.reset(); i.regionRect = i.askedRect = {}; i.regionSize = {};
        } else if (stale || m_items[id].askedRect != c.rect || m_items[id].regionSize != c.region) {
            m_items[id].askedRect = c.rect; m_items[id].regionSize = c.region;
            if (auto t = make(source.picture(*w.object, c.region, c.rect, assets))) { m_items[id].region = std::move(t); m_items[id].regionRect = c.rect; }
        }
    }
    qint64 total = bytes();
    if (total <= Limit) return;
    QVector<std::pair<quint64, ObjectId>> old;
    for (auto it = m_items.cbegin(); it != m_items.cend(); ++it) if (it->used != m_round) old << std::pair{it->used, it.key()};
    std::sort(old.begin(), old.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [used, id] : old) {
        if (total <= Limit) break;
        total -= m_items.take(id).bytes();
    }
}
}  // namespace wb::render
