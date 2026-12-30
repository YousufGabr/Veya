#include "ScribbleDetector.h"
#include "RecognizeTuning.h"
#include <algorithm>

namespace wb {
using namespace geo;
using namespace tuning;
namespace {

Points onBoard(const Object& o, Points p) {
    for (auto& q : p) q = o.origin + turned(q, o.rotation);
    return p;
}
Points strokePath(const Object& o) {
    Points p;
    if (const auto* s = o.as<StrokeData>()) for (const auto& q : s->points) p << QPointF(q.x, q.y);
    return onBoard(o, p);
}

// The lines of ink objects, on the board. Closed ones end where they start.
QVector<Points> inkLines(const Object& o) {
    if (o.type() == ObjectType::Stroke) return {strokePath(o)};
    if (const auto* f = o.as<FragmentData>()) {
        QVector<Points> out;
        for (const auto& ring : f->rings) {
            if (ring.isEmpty()) continue;
            Points p(ring.begin(), ring.end());
            p << p.first();
            out << onBoard(o, p);
        }
        return out;
    }
    const auto* s = o.as<ShapeData>();
    if (!s || s->vertices.isEmpty()) return {};
    Points p = s->vertices;
    if (s->kind == ShapeKind::Ellipse) {
        const QPointF r = p.first();
        p.clear();
        for (int i = 0; i <= 64; ++i) p << QPointF(r.x() * std::cos(i * 0.0981747704), r.y() * std::sin(i * 0.0981747704));
    } else if (s->kind == ShapeKind::Polygon) {
        p << p.first();
    }
    return {onBoard(o, p)};
}

double inkCovered(const Scribble& s, const QVector<Points>& lines) {
    double all = 0, inside = 0;
    for (const auto& line : lines) {
        const double l = length(line);
        if (l <= 0) {                                      // a dot
            if (!line.isEmpty()) { all += 1e-6; inside += s.contains(line.first()) ? 1e-6 : 0; }
            continue;
        }
        const int n = std::clamp(int(l / (s.size * 0.02)), 24, 400);
        for (const auto& q : resampled(line, n)) inside += s.contains(q) ? l / n : 0;
        all += l;
    }
    return all > 0 ? inside / all : 0;
}
double areaCovered(const Scribble& s, const Object& o) {
    const QRectF r = localBounds(o);
    constexpr int n = 14;
    int inside = 0;
    for (int i = 0; i < n; ++i) for (int j = 0; j < n; ++j) {
        const QPointF q(r.left() + (i + 0.5) / n * r.width(), r.top() + (j + 0.5) / n * r.height());
        inside += s.contains(o.origin + turned(q, o.rotation));
    }
    return inside / double(n * n);
}

// Filling a closed outline turns at the outline; erasing it goes past.
bool shades(const Scribble& s, const QVector<Points>& lines) {
    if (lines.size() != 1) return false;
    const Points& line = lines.first();
    if (line.size() < 3 || dist(line.first(), line.last()) > ClosedGap * length(line)) return false;
    if (std::abs(signedArea(line)) < 0.1 * s.size * s.size) return false;
    int near = 0;
    for (const int t : s.turns) near += outlineDistance(s.path[t], line, false) < ShadingEdge * s.size;
    return near >= ShadingShare * double(s.turns.size());
}

}  // namespace

std::optional<Scribble> Scribble::from(const Points& raw, const ScribbleLimits& limits) {
    Scribble s;
    const double size = diagonal(raw), step = size * 0.004;
    if (size <= 0 || !std::isfinite(size)) return {};
    for (const auto& q : raw) if (s.path.isEmpty() || dist(s.path.last(), q) > step) s.path << q;
    if (s.path.size() < limits.reversals + 2) return {};
    const double drawn = length(s.path);
    if (drawn < limits.density * size) return {};
    s.size = size;

    // Main direction: where most of the drawn length points to, forwards or backwards.
    double cs = 0, sn = 0;
    for (qsizetype i = 1; i < s.path.size(); ++i) {
        const QPointF d = s.path[i] - s.path[i - 1];
        const double l = norm(d), a = 2 * std::atan2(d.y(), d.x());
        cs += l * std::cos(a); sn += l * std::sin(a);
    }
    const double angle = std::atan2(sn, cs) / 2;
    const QPointF dir(std::cos(angle), std::sin(angle));

    // Turns: first with a coarse limit, then again with one that fits the typical sweep.
    const auto turnsWith = [&](double limit) {
        QVector<int> t{0};
        int high = 0, low = 0, heading = 0;
        for (int i = 1; i < s.path.size(); ++i) {
            const double v = dot(s.path[i], dir);
            if (v > dot(s.path[high], dir)) high = i;
            if (v < dot(s.path[low], dir)) low = i;
            if (heading >= 0 && dot(s.path[high], dir) - v > limit) {
                if (heading > 0 || high > 0) t << high;
                heading = -1; low = i;
            } else if (heading <= 0 && v - dot(s.path[low], dir) > limit) {
                if (heading < 0 || low > 0) t << low;
                heading = 1; high = i;
            }
        }
        const int last = heading > 0 ? high : low;
        if (heading != 0 && last > t.last()) t << last;
        t.erase(std::unique(t.begin(), t.end()), t.end());
        return t;
    };
    const auto sweep = [&](const QVector<int>& t, qsizetype i) { return std::abs(dot(s.path[t[i]] - s.path[t[i - 1]], dir)); };
    const auto typical = [&](const QVector<int>& t) {
        QVector<double> l;
        for (qsizetype i = 1; i < t.size(); ++i) l << sweep(t, i);
        if (l.isEmpty()) return 0.0;
        std::nth_element(l.begin(), l.begin() + l.size() / 2, l.end());
        return l[l.size() / 2];
    };
    s.turns = turnsWith(size * 0.08);
    s.turns = turnsWith(std::max(size * 0.03, ScribbleHysteresis * typical(s.turns)));
    if (s.turns.size() < limits.reversals + 2) return {};
    const double middle = typical(s.turns);
    int similar = 0;
    double direct = 0;
    for (qsizetype i = 1; i < s.turns.size(); ++i) {
        const double l = sweep(s.turns, i);
        similar += l >= SweepMin * middle && l <= SweepMax * middle;
        direct += dist(s.path[s.turns[i]], s.path[s.turns[i - 1]]);
    }
    if (similar < SweepShare * double(s.turns.size() - 1) || similar < limits.reversals + 1) return {};
    double smooth = 0;
    QPointF at = s.path.first();
    for (const auto& q : s.path)
        if (const double l = dist(at, q); l >= SweepTremble * middle) { smooth += l; at = q; }
    if (smooth > limits.detour * direct) return {};

    double least = INFINITY, most = -INFINITY;
    for (const auto& q : s.path) { const double v = cross(dir, q); least = std::min(least, v); most = std::max(most, v); }
    if (most - least < ScribbleMinBreadth * middle) return {};
    if (most - least > limits.spacing * middle * double(s.turns.size() - 1)) return {};

    for (qsizetype i = 2; i < s.turns.size(); ++i) {
        const auto r = std::minmax_element(s.path.begin() + s.turns[i - 2], s.path.begin() + s.turns[i] + 1,
                                           [](QPointF a, QPointF b) { return a.x() < b.x(); });
        const auto v = std::minmax_element(s.path.begin() + s.turns[i - 2], s.path.begin() + s.turns[i] + 1,
                                           [](QPointF a, QPointF b) { return a.y() < b.y(); });
        s.strips << QRectF(QPointF(r.first->x(), v.first->y()), QPointF(r.second->x(), v.second->y()));
    }
    return s;
}

bool Scribble::contains(QPointF q) const {
    for (qsizetype k = 0; k < strips.size(); ++k) {
        const QRectF& r = strips[k];
        if (q.x() < r.left() || q.x() > r.right() || q.y() < r.top() || q.y() > r.bottom()) continue;
        bool inside = false;                               // two sweeps and the line joining their ends
        const int a = turns[k], b = turns[k + 2];
        for (int i = a, j = b; i <= b; j = i++) {
            const QPointF p = path[i], o = path[j];
            if ((p.y() > q.y()) != (o.y() > q.y()) && q.x() < (o.x() - p.x()) * (q.y() - p.y()) / (o.y() - p.y()) + p.x())
                inside = !inside;
        }
        if (inside) return true;
    }
    return false;
}

std::optional<QVector<ObjectId>> ScribbleDetector::detect(const Object& stroke, const Document& doc, ScribbleSensitivity sensitivity) const {
    const auto* data = stroke.as<StrokeData>();
    if (!data || data->texture == Texture::Highlighter) return {};
    const ScribbleLimits& limits = Scribbles[size_t(sensitivity)];
    const auto s = Scribble::from(strokePath(stroke), limits);
    if (!s) return {};

    QVector<ObjectId> out;
    bool reason = false;
    QRectF area = s->strips.first();
    for (const auto& r : s->strips) area = area.united(r);
    for (const auto& o : doc.query(area.adjusted(-1, -1, 1, 1))) {
        if (o->id == stroke.id || !isErasable(o->type(), EraseMode::Object)) continue;
        if (!stroke.z.isEmpty() && std::pair(o->z, o->id) > std::pair(stroke.z, stroke.id)) continue;   // newer
        if (!isInk(o->type())) {
            if (areaCovered(*s, *o) < limits.covered) continue;
            reason = true;
        } else {
            const auto lines = inkLines(*o);
            if (inkCovered(*s, lines) < limits.covered || shades(*s, lines)) continue;
            // A second layer over older shading is shading too. It goes only together with something else.
            // Strict limits for the new line must not make the older one look like something else.
            const auto& older = Scribbles[size_t(std::max(sensitivity, ScribbleSensitivity::Normal))];
            reason = reason || o->type() != ObjectType::Stroke || !Scribble::from(lines.first(), older);
        }
        out << o->id;
    }
    if (!reason) return {};
    return out;
}

}  // namespace wb
