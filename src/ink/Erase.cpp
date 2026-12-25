#include "InkGeometry.h"
#include "InkTuning.h"

namespace wb::ink {
using namespace Clipper2Lib;
namespace {

// The path without points that change it by less than the tolerance.
std::vector<QPointF> thinned(const std::vector<QPointF>& in, double tolerance) {
    if (in.size() < 3) return in;
    std::vector<char> keep(in.size(), 0);
    keep.front() = keep.back() = 1;
    std::vector<std::pair<size_t, size_t>> todo{{0, in.size() - 1}};
    while (!todo.empty()) {
        const auto [a, b] = todo.back();
        todo.pop_back();
        double worst = tolerance;
        size_t k = 0;
        for (size_t i = a + 1; i < b; ++i)
            if (const double d = distance(in[i], in[a], in[b]); d > worst) { worst = d; k = i; }
        if (!k) continue;
        keep[k] = 1;
        todo.push_back({a, k});
        todo.push_back({k, b});
    }
    std::vector<QPointF> out;
    for (size_t i = 0; i < in.size(); ++i) if (keep[i]) out.push_back(in[i]);
    return out;
}

// Everything a circle touches while moving from a to b.
Path64 capsule(QPointF a, QPointF b, double radius, int half) {
    const double step = M_PI / half, start = a == b ? 0 : std::atan2(b.y() - a.y(), b.x() - a.x()) - M_PI / 2;
    const double r = radius * std::sqrt(step / std::sin(step));      // polygon with the area of the circle
    Path64 p;
    p.reserve(size_t(2 * half + 2));
    for (int i = 0; i <= half; ++i) p.push_back(toUnits(b + QPointF(std::cos(start + i * step), std::sin(start + i * step)) * r));
    for (int i = half; i <= 2 * half; ++i) p.push_back(toUnits(a + QPointF(std::cos(start + i * step), std::sin(start + i * step)) * r));
    StripDuplicates(p, true);
    return p;
}

bool boxesMeet(QPointF a, QPointF b, const QRectF& r, double m) {
    return std::max(a.x(), b.x()) >= r.left() - m && std::min(a.x(), b.x()) <= r.right() + m &&
           std::max(a.y(), b.y()) >= r.top() - m && std::min(a.y(), b.y()) <= r.bottom() + m;
}

using Moves = std::vector<std::pair<QPointF, QPointF>>;

bool touches(const Moves& moves, double radius, const QVector<QPolygonF>& rings) {
    for (const auto& [a, b] : moves) {
        for (const auto& r : rings) for (qsizetype i = 0, n = r.size(), j = n - 1; i < n; j = i++)
            if (boxesMeet(a, b, QRectF(r[i], r[j]).normalized(), radius) && distance(a, b, r[j], r[i]) < radius) return true;
        if (inside(rings, a)) return true;
    }
    return false;
}

bool touches(const Moves& moves, double radius, const Ribbon& r) {
    const auto& p = r.points;
    const auto side = [](const RibbonPoint& q, double f) {
        return q.center + QPointF(double(q.normal.x()), double(q.normal.y())) * (double(q.halfWidth) * f);
    };
    for (const auto& [a, b] : moves) {
        if (p.size() == 1 && distance(p[0].center, a, b) < radius + double(p[0].halfWidth)) return true;
        for (qsizetype i = 1; i < p.size(); ++i) {
            const auto &c = p[i - 1], &d = p[i];
            const double half = double(std::max(c.halfWidth, d.halfWidth));
            if (!boxesMeet(a, b, QRectF(c.center, d.center).normalized(), radius + half)) continue;
            if (distance(a, b, c.center, d.center) >= radius + half) continue;
            if (r.roundCaps) return true;
            if (touches({{a, b}}, radius, {QPolygonF{side(c, -1), side(d, -1), side(d, 1), side(c, 1)}})) return true;
        }
    }
    return false;
}

// All capsules together. Long paths overlap themselves many times, so neighbours are joined first.
Paths64 swept(const Moves& moves, double radius, int half) {
    Paths64 all;
    for (const auto& [a, b] : moves) all.push_back(capsule(a, b, radius, half));
    for (size_t group = 24; all.size() > 48;) {
        const size_t before = all.size();
        Paths64 next;
        for (size_t i = 0; i < all.size(); i += group) {
            Paths64 part(all.begin() + qsizetype(i), all.begin() + qsizetype(std::min(all.size(), i + group)));
            for (auto& p : Union(part, FillRule::NonZero)) next.push_back(std::move(p));
        }
        all = std::move(next);
        if (all.size() * 2 > before) break;        // holes and separate places: joining more does not pay
    }
    return all;
}

struct Piece { Paths64 rings; double area = 0; };

void collect(const PolyPath64& node, std::vector<Piece>& out) {
    for (size_t i = 0; i < node.Count(); ++i) {
        const PolyPath64& outer = *node[i];
        Piece p;
        p.rings.push_back(outer.Polygon());
        p.area = std::abs(unitArea(outer.Polygon()));
        for (size_t k = 0; k < outer.Count(); ++k) {
            p.rings.push_back(outer[k]->Polygon());
            p.area -= std::abs(unitArea(outer[k]->Polygon()));
            collect(*outer[k], out);                                 // islands inside a hole
        }
        out.push_back(std::move(p));
    }
}

// The parts of the dashes that lie in a piece of the line.
Paths64 dashesIn(const Paths64& piece, const Paths64& dashes) {
    PolyTree64 tree;
    Clipper64 c;
    c.PreserveCollinear(false);
    c.AddSubject(dashes);
    c.AddClip(piece);
    c.Execute(ClipType::Intersection, FillRule::NonZero, tree);
    std::vector<Piece> found;
    collect(tree, found);
    Paths64 out;
    for (auto& p : found) for (auto& r : p.rings) out.push_back(std::move(r));
    return out;
}

size_t points(const Paths64& rings) { size_t n = 0; for (const auto& r : rings) n += r.size(); return n; }

// Simplified rings have to be united again, because moved edges may cross.
std::vector<Piece> unitedPieces(const Paths64& thin) {
    PolyTree64 tree;
    Clipper64 c;
    c.PreserveCollinear(false);
    c.AddSubject(thin);
    c.Execute(ClipType::Union, FillRule::Positive, tree);
    std::vector<Piece> out;
    collect(tree, out);
    return out;
}

// The average pressure in this part of a stroke, or of the whole stroke if no point lies there.
float pressureIn(const StrokeData& s, const QRectF& part) {
    double here = 0, all = 0;
    int count = 0;
    for (const auto& p : s.points) {
        all += p.pressure;
        if (part.contains(QPointF(p.x, p.y))) { here += p.pressure; ++count; }
    }
    return float(count ? here / count : s.points.isEmpty() ? 0.5 : all / double(s.points.size()));
}

}  // namespace

std::optional<QVector<ObjectPtr>> Geometry::erase(const ObjectPtr& o, const QVector<QPointF>& worldPath, double radius) const {
    if (!o || !isInk(o->type()) || !(radius > 0) || !std::isfinite(radius)) return {};
    std::vector<QPointF> path;
    path.reserve(size_t(worldPath.size()));
    for (const auto& p : worldPath) if (std::isfinite(p.x()) && std::isfinite(p.y())) path.push_back(toLocal(*o, p));
    if (path.empty()) return {};

    // Quick rejection: first by bounds, then by the real distance.
    const QRectF box = localBounds(*o);
    const auto movesNear = [&](const std::vector<QPointF>& p) {
        Moves m;
        if (p.size() == 1 && boxesMeet(p[0], p[0], box, radius)) m.push_back({p[0], p[0]});
        for (size_t i = 1; i < p.size(); ++i) if (boxesMeet(p[i - 1], p[i], box, radius)) m.push_back({p[i - 1], p[i]});
        return m;
    };
    if (movesNear(path).empty()) return {};
    const Moves moves = movesNear(thinned(path, std::min(0.1, radius * 0.005)));
    if (moves.empty()) return {};

    const auto *stroke = o->as<StrokeData>();
    const auto *shape = o->as<ShapeData>();
    const auto *fragment = o->as<FragmentData>();
    // Fragments keep this accuracy forever, so it is finer than on screen.
    const double tolerance = stroke || shape ? std::clamp(double(stroke ? stroke->thickness : shape->thickness) * 0.01, 0.005, 0.04) : 0.02;
    // Often true when zoomed out: one move covers the whole object, and nothing has to be calculated.
    const auto covered = [&](const auto& by) { return std::any_of(moves.begin(), moves.end(), [&](const auto& m) { return by(m.first, m.second); }); };
    if (covered([&](QPointF a, QPointF b) {
            for (const QPointF p : {box.topLeft(), box.topRight(), box.bottomLeft(), box.bottomRight()}) if (distance(p, a, b) >= radius) return false;
            return true;
        })) return QVector<ObjectPtr>{};
    Paths64 subject, dashes;                       // dashes: what is seen of the subject, if it is not everything
    bool together = false;                         // the rest of a dashed line stays one object
    if (stroke) {
        const Ribbon r = ribbon(*stroke, tolerance);
        if (!touches(moves, radius, r)) return {};
        if (covered([&](QPointF a, QPointF b) {
                return std::all_of(r.points.begin(), r.points.end(), [&](const RibbonPoint& p) { return distance(p.center, a, b) + double(p.halfWidth) < radius; });
            })) return QVector<ObjectPtr>{};
        subject = parts(r, tolerance);
    } else {
        const auto rings = fragment ? fragment->rings : outline(*o, tolerance);
        if (!touches(moves, radius, rings)) return {};
        if (covered([&](QPointF a, QPointF b) {
                return std::all_of(rings.begin(), rings.end(), [&](const QPolygonF& r) {
                    return std::all_of(r.begin(), r.end(), [&](QPointF p) { return distance(p, a, b) < radius; }); });
            })) return QVector<ObjectPtr>{};
        const bool dashed = shape && shape->style != LineStyle::Solid;
        subject = parts(dashed ? solid(*o) : *o, tolerance);
        if (dashed) dashes = parts(*o, tolerance);
        together = fragment && std::count_if(subject.begin(), subject.end(), [](const Path64& p) { return Area(p) > 0; }) > 1;
    }

    const int half = std::max(8, arcSteps(radius, M_PI, std::clamp(radius * 0.002, 0.005, 0.05)));

    PolyTree64 tree;
    {
        Clipper64 c;
        c.PreserveCollinear(false);
        c.AddSubject(subject);
        c.AddClip(swept(moves, radius, half));
        c.Execute(ClipType::Difference, FillRule::NonZero, tree);
    }
    std::vector<Piece> todo;
    collect(tree, todo);
    if (together) {
        std::vector<Piece> joined;
        for (auto& p : todo) {
            if (joined.empty() || points(joined.back().rings) + points(p.rings) > size_t(tuning::MaxPiecePoints)) joined.push_back({});
            for (auto& r : p.rings) joined.back().rings.push_back(std::move(r));
            joined.back().area += p.area;
        }
        todo = std::move(joined);
    }
    std::erase_if(todo, [](const Piece& p) { return p.area < tuning::MinPieceArea; });
    // The eraser leaves many small corners when it moves slowly. Remove them once it is worth the time.
    Paths64 all, thin;
    for (const auto& p : todo) for (const auto& r : p.rings) {
        all.push_back(r);
        thin.push_back(SimplifyPath(r, tolerance / 4 * Units));
    }
    if (!together && points(thin) * 4 < points(all) * 3) todo = unitedPieces(thin);

    QVector<ObjectPtr> out;
    double coarse = tolerance / 2;
    for (int round = 0; !todo.empty(); ++round, coarse *= 2) {
        std::vector<Piece> large;
        for (auto& p : todo) {
            if (p.area < tuning::MinPieceArea) continue;
            if (points(p.rings) > size_t(tuning::MaxPiecePoints)) {
                if (round < 12) { large.push_back(std::move(p)); continue; }
                // Still too many: only the largest holes stay.
                std::sort(p.rings.begin() + 1, p.rings.end(), [](const Path64& a, const Path64& b) { return std::abs(Area(a)) > std::abs(Area(b)); });
                while (p.rings.size() > 1 && points(p.rings) > size_t(tuning::MaxPiecePoints)) p.rings.pop_back();
            }
            FragmentData f;
            f.texture = stroke ? stroke->texture : shape ? shape->texture : fragment->texture;
            f.color = stroke ? stroke->color : shape ? shape->color : fragment->color;
            if (fragment) { f.grainOffset = fragment->grainOffset; f.grainPressure = fragment->grainPressure; }
            if (!dashes.empty()) p.rings = dashesIn(p.rings, dashes);
            for (const auto& r : p.rings) f.rings << toRing(r);
            if (f.rings.isEmpty()) continue;
            if (stroke) { f.grainOffset = stroke->grainOffset; f.grainPressure = pressureIn(*stroke, f.rings[0].boundingRect()); }
            Object n = *o;
            n.id = newId();
            n.data = std::move(f);
            out << recentred(std::move(n));
        }
        todo.clear();
        for (const auto& p : large) for (auto& q : unitedPieces(SimplifyPaths(p.rings, coarse * Units))) todo.push_back(std::move(q));
    }
    return out;
}

}  // namespace wb::ink
