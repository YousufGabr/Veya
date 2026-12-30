#include "LiveMotion.h"
#include <algorithm>
#include <cmath>

namespace wb {
namespace {

constexpr double UsualGapMs = 100, ShortestMs = 16, LongestMs = 200;
constexpr double PauseMs = 350;                         // a longer gap says nothing about the rate
constexpr double Spare = 1.15;                          // a little late is smoother than a stop before each update
constexpr qsizetype MaxInkPoints = 50'000;

QTransform between(const QTransform& a, const QTransform& b, double t) {
    const auto mix = [t](double x, double y) { return x + (y - x) * t; };
    return QTransform(mix(a.m11(), b.m11()), mix(a.m12(), b.m12()), mix(a.m21(), b.m21()),
                      mix(a.m22(), b.m22()), mix(a.dx(), b.dx()), mix(a.dy(), b.dy()));
}

}  // namespace

void LiveMotion::Glide::restart(qint64 now) {
    const double gap = arrived < 0 ? PauseMs : double(now - arrived);
    apart = gap >= PauseMs ? UsualGapMs : apart + (std::clamp(gap, ShortestMs, LongestMs) - apart) * 0.3;
    arrived = start = now;
    length = apart * Spare;
    running = true;
}

double LiveMotion::Glide::at(qint64 now) {
    if (!running) return 1;
    const double t = std::clamp(double(now - start) / length, 0.0, 1.0);
    if (t >= 1) running = false;
    return t;
}

QPointF LiveMotion::tip(const LiveInk& ink, double index) {
    const auto& p = ink.stroke.points;
    if (p.isEmpty()) return ink.origin;
    const qsizetype i = std::clamp<qsizetype>(qsizetype(index), 0, p.size() - 1), j = std::min(i + 1, p.size() - 1);
    const double t = std::clamp(index - double(i), 0.0, 1.0);
    return ink.origin + QPointF(p[i].x + (p[j].x - p[i].x) * t, p[i].y + (p[j].y - p[i].y) * t);
}

QPointF LiveMotion::alongPath(const QVector<QPointF>& path, double t) {
    if (path.isEmpty()) return {};
    if (path.size() == 1 || t <= 0.0) return path.first();
    if (t >= 1.0) return path.last();
    double total = 0.0;
    for (qsizetype i = 1; i < path.size(); ++i) {
        total += std::hypot(path[i].x() - path[i - 1].x(), path[i].y() - path[i - 1].y());
    }
    if (total <= 1e-6) return path.last();
    double target = t * total;
    for (qsizetype i = 1; i < path.size(); ++i) {
        const QPointF a = path[i - 1], b = path[i];
        const double seg = std::hypot(b.x() - a.x(), b.y() - a.y());
        if (target <= seg && seg > 1e-9) {
            const double u = target / seg;
            return QPointF(a.x() + (b.x() - a.x()) * u, a.y() + (b.y() - a.y()) * u);
        }
        target -= seg;
    }
    return path.last();
}

void LiveMotion::cursor(const LiveCursor& c, qint64 now) {
    Peer& p = m_peers[c.userId];
    if (p.ink) return;                                  // the pointer is where the ink ends
    QVector<QPointF> pts;
    const auto appendDistinct = [&pts](const QPointF& pt) {
        if (pts.isEmpty() || std::hypot(pt.x() - pts.last().x(), pt.y() - pts.last().y()) > 1e-6) {
            pts.append(pt);
        }
    };
    if (!p.cursor) {
        const QPointF start = c.path.isEmpty() ? c.boardPos : c.path.first();
        p.cursor = LiveCursor{c.userId, start, c.tool, {}};
        appendDistinct(start);
    } else {
        p.cursor->tool = c.tool;
        appendDistinct(p.cursor->boardPos);
    }
    if (!c.path.isEmpty()) {
        for (const QPointF& pt : c.path) appendDistinct(pt);
    }
    appendDistinct(c.boardPos);
    p.cursorPath = std::move(pts);
    p.cursorGlide.restart(now);
}

void LiveMotion::ink(const LiveInkChunk& c, qint64 now) {
    if (c.points.isEmpty()) return;
    Peer& p = m_peers[c.userId];
    if (c.reset || !p.ink) {
        LiveInk ink;
        ink.origin = c.origin;
        ink.stroke.texture = c.texture;
        ink.stroke.color = c.color;
        ink.stroke.thickness = c.thickness;
        p.ink = std::move(ink);
        p.inkBase = std::max(0, c.from);                // more than 0 for someone who joined during the stroke
        p.inkShown = 0;
        p.inkGlide = {};
    }
    auto& points = p.ink->stroke.points;
    // The end of a stroke still changes while it is drawn, so each chunk replaces it. Older apps only add points.
    if (c.from >= 0) points.resize(std::clamp<qsizetype>(c.from - p.inkBase, 0, points.size()));
    if (points.size() + c.points.size() <= MaxInkPoints) points.append(c.points);
    p.ink->stablePoints = int(std::clamp<qsizetype>(c.stablePoints - p.inkBase, 0, points.size()));
    p.inkFrom = std::clamp(p.inkShown, 0.0, double(std::max<qsizetype>(0, points.size() - 1)));
    p.inkNew = true;
    p.inkGlide.restart(now);
}

void LiveMotion::endInk(const QString& userId, qint64 now) {
    const auto it = m_peers.find(userId);
    if (it == m_peers.end() || !it->ink) return;
    const QPointF end = tip(*it->ink, double(it->ink->stroke.points.size() - 1));
    it->ink.reset();
    it->inkNew = false;
    it->inkGlide = {};
    if (!it->cursor) it->cursor = LiveCursor{userId, end, ToolId::Draw, {}};
    it->cursorPath = {it->cursor->boardPos, end};
    it->cursorGlide.restart(now);
}

void LiveMotion::lift(const QString& userId, const QSet<ObjectId>& ids, const QTransform& t, qint64 now) {
    Peer& p = m_peers[userId];
    if (p.ids != ids) {
        p.ids = ids;
        p.liftShown = {};
        p.liftGlide = {};
    }
    p.liftFrom = p.liftShown;
    p.liftTo = t;
    p.liftNew = true;
    p.liftGlide.restart(now);
}

void LiveMotion::endLift(const QString& userId) {
    const auto it = m_peers.find(userId);
    if (it == m_peers.end()) return;
    it->ids.clear();
    it->liftShown = {};
    it->liftNew = false;
    it->liftGlide = {};
}

void LiveMotion::remove(const QString& userId) { m_peers.remove(userId); }
void LiveMotion::clear() { m_peers.clear(); }

LiveMotion::Frame LiveMotion::step(qint64 now) {
    Frame f;
    for (auto it = m_peers.begin(); it != m_peers.end(); ++it) {
        Peer& p = *it;
        if (p.ink && (p.inkNew || p.inkGlide.running)) {
            const double last = double(p.ink->stroke.points.size() - 1);
            p.inkShown = p.inkFrom + (last - p.inkFrom) * p.inkGlide.at(now);
            p.inkNew = false;
            p.cursorGlide = {};
            const LiveCursor c{it.key(), tip(*p.ink, p.inkShown), ToolId::Draw};
            if (p.cursor != c) { p.cursor = c; f.cursors = true; }
            f.inks << it.key();
        } else if (p.cursor && p.cursorGlide.running) {
            p.cursor->boardPos = alongPath(p.cursorPath, p.cursorGlide.at(now));
            f.cursors = true;
        }
        if (!p.ids.isEmpty() && (p.liftNew || p.liftGlide.running)) {
            p.liftShown = between(p.liftFrom, p.liftTo, p.liftGlide.at(now));
            p.liftNew = false;
            f.lifts << it.key();
        }
    }
    return f;
}

bool LiveMotion::moving() const {
    return std::any_of(m_peers.cbegin(), m_peers.cend(), [](const Peer& p) {
        return p.cursorGlide.running || p.inkGlide.running || p.liftGlide.running;
    });
}

QVector<LiveCursor> LiveMotion::cursors() const {
    QVector<LiveCursor> out;
    out.reserve(m_peers.size());
    for (const Peer& p : m_peers) if (p.cursor) out << *p.cursor;
    // In a fixed order, so that a pointer keeps its place in the interface.
    std::sort(out.begin(), out.end(), [](const LiveCursor& a, const LiveCursor& b) { return a.userId < b.userId; });
    return out;
}

bool LiveMotion::hasInk(const QString& userId) const {
    const auto it = m_peers.constFind(userId);
    return it != m_peers.constEnd() && it->ink;
}

std::optional<LiveInk> LiveMotion::ink(const QString& userId) const {
    const auto it = m_peers.constFind(userId);
    if (it == m_peers.constEnd() || !it->ink) return std::nullopt;
    const LiveInk& all = *it->ink;
    const auto& points = all.stroke.points;
    const qsizetype whole = std::min<qsizetype>(qsizetype(it->inkShown) + 1, points.size());
    LiveInk out;
    out.origin = all.origin;
    out.stroke.texture = all.stroke.texture;
    out.stroke.color = all.stroke.color;
    out.stroke.thickness = all.stroke.thickness;
    out.stroke.points = points.first(whole);
    out.stablePoints = int(std::min<qsizetype>(all.stablePoints, whole));
    if (const double part = it->inkShown - std::floor(it->inkShown); part > 0.001 && whole < points.size()) {
        const InkPoint a = points[whole - 1], b = points[whole];
        const auto mix = [part](float x, float y) { return float(x + (y - x) * part); };
        out.stroke.points << InkPoint{mix(a.x, b.x), mix(a.y, b.y), mix(a.pressure, b.pressure)};
    }
    return out;
}

QTransform LiveMotion::lifted(const QString& userId) const {
    const auto it = m_peers.constFind(userId);
    return it == m_peers.constEnd() ? QTransform() : it->liftShown;
}

QSet<ObjectId> LiveMotion::liftedIds(const QString& userId) const {
    const auto it = m_peers.constFind(userId);
    return it == m_peers.constEnd() ? QSet<ObjectId>() : it->ids;
}

}  // namespace wb
