#include "Live.h"
#include <algorithm>
#include <cmath>

namespace wb::render {
namespace {
constexpr int Context = 8, SealAfter = 48;
double gap(const InkPoint& a, const InkPoint& b) { return std::hypot(a.x - b.x, a.y - b.y); }
}

bool LiveStroke::accepts(const LiveInk& l) const {
    const auto& s = l.stroke;
    return m_points.isEmpty() || (l.origin == m_origin && s.texture == m_style.texture && s.color == m_style.color && s.thickness == m_style.thickness
                                  && l.stablePoints >= m_stable && s.points.size() >= m_stable && !s.points.isEmpty()
                                  && (m_stable == 0 || (s.points[0] == m_points[0] && s.points[m_stable - 1] == m_points[m_stable - 1])));
}
void LiveStroke::update(const LiveInk& l) {
    m_origin = l.origin;
    m_style.texture = l.stroke.texture; m_style.color = l.stroke.color; m_style.thickness = l.stroke.thickness;
    const auto& p = l.stroke.points;
    const qsizetype from = std::min<qsizetype>(m_stable, p.size());
    m_points.resize(p.size());
    std::copy(p.cbegin() + from, p.cend(), m_points.begin() + from);
    m_stable = int(std::clamp<qsizetype>(l.stablePoints, 0, p.size()));
    m_dirty = true;
}
void LiveStroke::lost() { m_pieces.clear(); m_tail.reset(); m_sealed = 0; m_dirty = true; }

bool LiveStroke::matches(const Object& o) const {
    const auto* s = o.as<StrokeData>();
    if (!s || s->points.isEmpty() || m_points.isEmpty() || o.rotation != 0) return false;
    const QPointF a = o.origin + QPointF(s->points[0].x, s->points[0].y), b = m_origin + QPointF(m_points[0].x, m_points[0].y);
    return s->texture == m_style.texture && s->color == m_style.color && s->thickness == m_style.thickness && std::hypot(a.x() - b.x(), a.y() - b.y()) < 0.5;
}

void LiveStroke::refresh(const IInkGeometry& ink, double tolerance) {
    if (!m_dirty) return;
    m_dirty = false;
    m_tail.reset();
    const int n = int(m_points.size());
    if (n == 0) return;
    // Points beside the part of interest take part in the calculation, so that the ends of the part are right.
    const double margin = m_style.thickness * 2;
    const auto back = [&](int i, int points) {
        double way = 0;
        for (const int start = i; i > 0 && (start - i < points || way < margin); --i) way += gap(m_points[i], m_points[i - 1]);
        return i;
    };
    const int start = back(m_sealed, Context);
    StrokeData part = m_style;
    part.points = m_points.sliced(start);
    const Ribbon r = ink.ribbon(part, tolerance);
    if (r.points.isEmpty()) return;
    const auto find = [&](int point, qsizetype from) {       // the ribbon goes through the points of the stroke
        const QPointF p(m_points[point].x, m_points[point].y);
        qsizetype best = from;
        double least = INFINITY;
        for (qsizetype i = from; i < r.points.size(); ++i) {
            const QPointF d = r.points[i].center - p;
            const double l = std::hypot(d.x(), d.y());
            if (l < least - 1e-9 || (l <= least + 1e-9 && i == best + 1)) { least = std::min(l, least); best = i; }
            else if (least < 1e-4) break;
        }
        return best;
    };
    const auto piece = [&](qsizetype a, qsizetype b, bool startCap, bool endCap) {
        Ribbon q;
        q.roundCaps = r.roundCaps;
        q.points = r.points.sliced(a, b - a + 1);
        MeshBuilder m(tolerance);
        m.ribbon(q, m_style, {}, {}, startCap, endCap);
        m.endObject();
        return m.finish(m_grave);
    };
    qsizetype from = m_sealed == 0 ? 0 : find(m_sealed, 0);
    const int seal = back(std::min(m_stable, n) - 1, Context);
    if (seal - m_sealed >= SealAfter) {
        const qsizetype to = find(seal, from);
        if (to > from) {
            m_pieces.push_back(piece(from, to, m_sealed == 0, false));
            m_sealed = seal;
            from = to;
        }
    }
    m_tail = piece(from, r.points.size() - 1, m_sealed == 0, true);
}

}  // namespace wb::render
