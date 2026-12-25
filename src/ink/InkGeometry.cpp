#include "InkGeometry.h"
#include "Curve.h"
#include "InkTuning.h"

namespace wb::ink {
using namespace Clipper2Lib;
namespace {

double cross(QPointF a, QPointF b) { return a.x() * b.y() - a.y() * b.x(); }
double cross(const Point64& a, const Point64& b, const Point64& c) {
    return double(b.x - a.x) * double(c.y - a.y) - double(b.y - a.y) * double(c.x - a.x);
}
QPointF unit(QPointF d) { const double l = std::hypot(d.x(), d.y()); return l > 0 ? d / l : QPointF(1, 0); }
QPointF normalOf(QPointF d) { return {-d.y(), d.x()}; }
QPointF turned(QPointF v, double a) { const double c = std::cos(a), s = std::sin(a); return {v.x() * c - v.y() * s, v.x() * s + v.y() * c}; }

struct Knot { QPointF p; double half, pressure; };

// A line of constant or changing width as a ribbon. Turns get their own fan of points around the corner,
// so the ribbon has round corners on the outside and never a spike.
QVector<RibbonPoint> strip(const std::vector<Knot>& in, bool closed, double tolerance) {
    std::vector<Knot> k;
    k.reserve(in.size());
    double size = 0;
    for (const auto& q : in) size = std::max({size, std::abs(q.p.x()), std::abs(q.p.y())});
    const double same = std::max(1e-5, size * 1e-7);
    for (const auto& q : in) {
        if (!k.empty() && std::hypot(q.p.x() - k.back().p.x(), q.p.y() - k.back().p.y()) <= same) {
            if (q.half > k.back().half) { k.back().half = q.half; k.back().pressure = q.pressure; }
        } else k.push_back(q);
    }
    while (closed && k.size() > 1 && std::hypot(k.front().p.x() - k.back().p.x(), k.front().p.y() - k.back().p.y()) <= same) k.pop_back();
    QVector<RibbonPoint> out;
    const size_t n = k.size();
    if (n == 0) return out;
    const auto put = [&](const Knot& q, QPointF normal) {
        out << RibbonPoint{q.p, QVector2D(float(normal.x()), float(normal.y())), float(q.half), float(q.pressure)};
    };
    if (n == 1) { put(k[0], {0, 1}); return out; }
    if (n == 2) closed = false;
    out.reserve(qsizetype(n + n / 4 + 2));
    const auto dir = [&](size_t i) { return unit(k[(i + 1) % n].p - k[i].p); };
    const auto corner = [&](const Knot& q, QPointF a, QPointF b) {
        const double angle = std::atan2(cross(a, b), QPointF::dotProduct(a, b));
        const double step = 2 * std::acos(std::clamp(1 - tolerance / std::max(q.half, 1e-9), 0.5, 0.9986));
        if (std::abs(angle) <= step) { put(q, normalOf(turned(a, angle / 2))); return; }
        const int c = int(std::ceil(std::abs(angle) / step));
        for (int i = 0; i <= c; ++i) put(q, normalOf(turned(a, angle * i / c)));
    };
    QPointF before = closed ? dir(n - 1) : dir(0);
    if (closed) corner(k[0], before, dir(0)); else put(k[0], normalOf(before));
    before = dir(0);
    for (size_t i = 1; i + 1 < n; ++i) { const QPointF next = dir(i); corner(k[i], before, next); before = next; }
    if (!closed) { put(k[n - 1], normalOf(before)); return out; }
    corner(k[n - 1], before, dir(n - 1));
    const RibbonPoint first = out.first();
    out << first;
    return out;
}

QPointF side(const RibbonPoint& p, double f) {
    return p.center + QPointF(double(p.normal.x()), double(p.normal.y())) * (double(p.halfWidth) * f);
}

void addRibbon(const QVector<RibbonPoint>& r, bool capStart, bool capEnd, double tolerance, Paths64& out) {
    const qsizetype n = r.size();
    if (n == 0) return;
    const auto arc = [&](const RibbonPoint& p, double start, double angle, bool closing) {
        const int c = arcSteps(p.halfWidth, angle, tolerance);
        Path64 q;
        const QPointF v = QPointF(double(p.normal.x()), double(p.normal.y())) * double(p.halfWidth);
        for (int i = 0; i < c + (closing ? 0 : 1); ++i) q.push_back(toUnits(p.center + turned(v, start + angle * i / c)));
        if (q.size() > 2 && Area(q) > 0) out.push_back(std::move(q));
    };
    if (n == 1) { arc(r[0], 0, 2 * M_PI, true); return; }
    if (capStart) arc(r.first(), 0, M_PI, false);         // the normal is a quarter turn ahead of the direction
    if (capEnd) arc(r.last(), M_PI, M_PI, false);
    // Pieces that lie properly side by side are joined into one long polygon. Pieces that fold over
    // themselves (inside of tight turns) become triangles, or they would cancel out their neighbours.
    Path64 left, right;
    const auto flush = [&] {
        if (left.size() > 1) {
            Path64 p = std::move(right);
            p.insert(p.end(), left.rbegin(), left.rend());
            out.push_back(std::move(p));
        }
        left.clear(); right.clear();
    };
    const auto triangle = [&](const Point64& a, const Point64& b, const Point64& c) {
        const double s = cross(a, b, c);
        if (s > 0) out.push_back({a, b, c});
        else if (s < 0) out.push_back({a, c, b});
    };
    Point64 l = toUnits(side(r[0], 1)), g = toUnits(side(r[0], -1));
    for (qsizetype i = 1; i < n; ++i) {
        if (r[i].center == r[i - 1].center) {          // a corner: one sector on each side
            flush();
            const Point64 c = toUnits(r[i].center);
            Path64 a{c, l}, b{c, g};
            for (; i < n && r[i].center == r[i - 1].center; ++i) { a.push_back(toUnits(side(r[i], 1))); b.push_back(toUnits(side(r[i], -1))); }
            --i;
            l = a.back(); g = b.back();
            for (Path64* p : {&a, &b}) {
                const double s = Area(*p);
                if (s < 0) std::reverse(p->begin(), p->end());
                if (s != 0) out.push_back(std::move(*p));
            }
            continue;
        }
        const Point64 l2 = toUnits(side(r[i], 1)), g2 = toUnits(side(r[i], -1));
        if (cross(g, g2, l2) >= 0 && cross(g2, l2, l) >= 0 && cross(l2, l, g) >= 0 && cross(l, g, g2) >= 0) {
            if (left.empty()) { left.push_back(l); right.push_back(g); }
            left.push_back(l2); right.push_back(g2);
        } else {
            flush();
            triangle(l, g, l2);
            triangle(g, l2, g2);
        }
        l = l2; g = g2;
    }
    flush();
}

void addPolygon(const QPolygonF& r, Paths64& out) {
    Path64 p = toPath(r);
    const double a = Area(p);
    if (a < 0) std::reverse(p.begin(), p.end());
    if (a != 0) out.push_back(std::move(p));
}

// The dashes or dots of a shape's line.
class Dashes {
public:
    Dashes(const ShapeData& h, double tolerance, Paths64& out)
        : m_half(h.thickness / 2.0), m_tolerance(tolerance), m_out(out),
          m_round(h.texture != Texture::Highlighter || h.style == LineStyle::Dotted) {
        const double t = h.thickness;
        const double seen = h.style == LineStyle::Dotted ? t : std::max(tuning::DashLength * t, tuning::DashLeast);
        const double gap = h.style == LineStyle::Dotted ? std::max(tuning::DotGap * t, tuning::DotGapLeast) : std::max(tuning::DashGap * t, tuning::DashGapLeast);
        m_core = m_round ? seen - t : seen;           // round ends add half a thickness on each side
        m_period = seen + gap;
    }
    void line(QPointF a, QPointF b) {                  // a whole dash at each end
        const std::vector<QPointF> p{a, b};
        const auto at = measure(p);
        fit(at.back());
        const double room = at.back() - m_core;
        const int n = std::max(1, int(std::lround(room / m_period)));
        if (room / n < m_period * 0.75) { piece(p, at, 0, at.back(), false, false); return; }
        for (int k = 0; k <= n; ++k) piece(p, at, k * room / n, k * room / n + m_core, false, false);
    }
    void loop(std::vector<QPointF> p) {                // closed; the first point is not repeated
        const size_t n = p.size();
        std::vector<size_t> corners;
        for (size_t i = 0; i < n; ++i) {
            const QPointF a = p[i] - p[(i + n - 1) % n], b = p[(i + 1) % n] - p[i];
            if (std::abs(std::atan2(cross(a, b), QPointF::dotProduct(a, b))) > tuning::DashCorner) corners.push_back(i);
        }
        if (corners.empty()) {
            p.push_back(p.front());
            const auto at = measure(p);
            const double all = at.back();
            fit(all);
            const int count = int(std::lround(all / m_period));
            if (count < 2) { addRibbon(strip(knots({p.begin(), p.begin() + qsizetype(n)}), true, m_tolerance), false, false, m_tolerance, m_out); return; }
            for (int k = 0; k < count; ++k) {
                const double middle = (k + 0.5) * all / count;
                piece(p, at, middle - m_core / 2, middle + m_core / 2, false, false);
            }
            return;
        }
        double all = 0;
        for (size_t i = 0; i < n; ++i) all += length(p[(i + 1) % n] - p[i]);
        fit(all);
        for (size_t c = 0; c < corners.size(); ++c) {  // from corner to corner, half a dash at each
            const size_t from = corners[c], to = corners[(c + 1) % corners.size()] + (c + 1 == corners.size() ? n : 0);
            std::vector<QPointF> run;
            for (size_t i = from; i <= to; ++i) run.push_back(p[i % n]);
            const auto at = measure(run);
            const double l = at.back();
            const int count = std::max(1, int(std::lround(l / m_period)));
            if (l / count < m_period * 0.75) { piece(run, at, 0, l, true, true); continue; }
            const double core = m_core * std::min(1.0, l / count / m_period);
            for (int k = 0; k <= count; ++k) {
                const double middle = k * l / count;
                piece(run, at, std::max(0.0, middle - core / 2), std::min(l, middle + core / 2), k == 0, k == count);
            }
        }
    }

private:
    static double length(QPointF d) { return std::hypot(d.x(), d.y()); }
    static std::vector<double> measure(const std::vector<QPointF>& p) {
        std::vector<double> at{0};
        for (size_t i = 1; i < p.size(); ++i) at.push_back(at.back() + length(p[i] - p[i - 1]));
        return at;
    }
    void fit(double all) {                             // not too many
        const double f = all / (m_period * tuning::MaxDashes);
        if (f > 1) { m_period *= f; m_core *= f; }
    }
    std::vector<Knot> knots(const std::vector<QPointF>& p) const {
        std::vector<Knot> k;
        for (const QPointF q : p) k.push_back({q, m_half, 0.5});
        return k;
    }
    void piece(const std::vector<QPointF>& p, const std::vector<double>& at, double from, double to, bool startCorner, bool endCorner) {
        const auto point = [&](double s, size_t i) {   // between i and i + 1
            const double l = at[i + 1] - at[i];
            return p[i] + (p[i + 1] - p[i]) * (l > 0 ? std::clamp((s - at[i]) / l, 0.0, 1.0) : 0.0);
        };
        const auto place = [&](double s) { return size_t(std::clamp<qsizetype>(std::upper_bound(at.begin(), at.end(), s) - at.begin() - 1, 0, qsizetype(at.size()) - 2)); };
        const size_t a = place(from), b = place(to);
        std::vector<QPointF> part{point(from, a)};
        for (size_t i = a + 1; i <= b; ++i) part.push_back(p[i]);
        if (to > from) part.push_back(point(to, b));
        addRibbon(strip(knots(part), false, m_tolerance), m_round || startCorner, m_round || endCorner, m_tolerance, m_out);
    }

    const double m_half, m_tolerance;
    Paths64& m_out;
    const bool m_round;
    double m_core, m_period;
};

void addShape(const ShapeData& h, double tolerance, Paths64& out) {
    const double w = h.thickness / 2.0;
    const bool solid = h.style == LineStyle::Solid;
    if (h.kind == ShapeKind::Ellipse) {
        if (h.vertices.isEmpty()) return;
        const double rx = std::abs(h.vertices[0].x()), ry = std::abs(h.vertices[0].y());
        const int n = std::clamp(4 * arcSteps(std::max(rx, ry) + w, M_PI / 2, tolerance / 2), 16, 2000);
        std::vector<Knot> k;
        for (int i = 0; i < n; ++i) k.push_back({{rx * std::cos(2 * M_PI * i / n), ry * std::sin(2 * M_PI * i / n)}, w, 0.5});
        if (!solid && std::max(rx, ry) > 0) {
            std::vector<QPointF> p;
            for (const auto& q : k) p.push_back(q.p);
            Dashes(h, tolerance / 2, out).loop(std::move(p));
            return;
        }
        addRibbon(strip(k, true, tolerance / 2), false, false, tolerance / 2, out);
        return;
    }
    QPolygonF v;
    for (const auto& p : h.vertices) if (v.isEmpty() || p != v.last()) v << p;
    if (h.kind == ShapeKind::Line) {
        const auto heads = arrowHeads(h);
        for (const auto& t : heads) addPolygon(t, out);
        if (v.size() < 2) { if (!v.isEmpty()) addRibbon(strip({{v[0], w, 0.5}}, false, tolerance), true, true, tolerance, out); return; }
        if (!solid) { Dashes(h, tolerance, out).line(v[0], v[1]); return; }
        const bool round = h.texture != Texture::Highlighter;
        addRibbon(strip({{v[0], w, 0.5}, {v[1], w, 0.5}}, false, tolerance), round || h.headStart, round || h.headEnd, tolerance, out);
        return;
    }
    if (v.size() > 1 && v.first() == v.last()) v.removeLast();
    const qsizetype n = v.size();
    if (n == 0) return;
    if (!solid && n > 2) { Dashes(h, tolerance, out).loop({v.begin(), v.end()}); return; }
    for (qsizetype i = 0; i < n; ++i) {       // edges
        const QPointF a = v[i], b = v[(i + 1) % n], m = normalOf(unit(b - a)) * w;
        if (a != b) addPolygon({a - m, b - m, b + m, a + m}, out);
    }
    for (qsizetype i = 0; i < n; ++i) {       // corners: sharp down to 60 degrees, round below
        const QPointF a = unit(v[i] - v[(i + n - 1) % n]), b = unit(v[(i + 1) % n] - v[i]);
        const double angle = std::atan2(cross(a, b), QPointF::dotProduct(a, b)), out_ = angle > 0 ? -w : w;
        if (std::abs(angle) < 1e-9) continue;
        const QPointF na = normalOf(a) * out_, nb = normalOf(b) * out_;
        QPolygonF q{v[i], v[i] + na};
        if (std::cos(angle / 2) >= 0.4999) q << v[i] + (na + nb) / (2 * std::cos(angle / 2) * std::cos(angle / 2));
        else for (int k = 1, c = arcSteps(w, std::abs(angle), tolerance); k < c; ++k) q << v[i] + turned(na, angle * k / c);
        q << v[i] + nb;
        addPolygon(q, out);
    }
}

}  // namespace

int arcSteps(double radius, double angle, double tolerance) {
    const double step = 2 * std::acos(std::clamp(1 - tolerance / std::max(radius, 1e-9), 0.7, 0.99999));
    return std::max(1, int(std::ceil(std::abs(angle) / step - 1e-9)));
}

double distance(QPointF p, QPointF a, QPointF b) {
    const QPointF d = b - a;
    const double l = QPointF::dotProduct(d, d);
    const double t = l > 0 ? std::clamp(QPointF::dotProduct(p - a, d) / l, 0.0, 1.0) : 0;
    return std::hypot(p.x() - a.x() - d.x() * t, p.y() - a.y() - d.y() * t);
}

double distance(QPointF a, QPointF b, QPointF c, QPointF d) {
    const double u = cross(b - a, c - a), v = cross(b - a, d - a), s = cross(d - c, a - c), t = cross(d - c, b - c);
    if (((u > 0 && v < 0) || (u < 0 && v > 0)) && ((s > 0 && t < 0) || (s < 0 && t > 0))) return 0;
    return std::min({distance(a, c, d), distance(b, c, d), distance(c, a, b), distance(d, a, b)});
}

Object solid(Object o) {
    if (auto* h = std::get_if<ShapeData>(&o.data)) h->style = LineStyle::Solid;
    return o;
}

QPointF toLocal(const Object& o, QPointF world) {
    const QPointF p = world - o.origin;
    return o.rotation == 0 ? p : turned(p, -qDegreesToRadians(o.rotation));
}

bool inside(const QVector<QPolygonF>& rings, QPointF p) {
    bool in = false;
    for (const auto& r : rings) {
        for (qsizetype i = 0, n = r.size(), j = n - 1; i < n; j = i++) {
            const QPointF a = r[i], b = r[j];
            if ((a.y() > p.y()) != (b.y() > p.y()) && p.x() < (b.x() - a.x()) * (p.y() - a.y()) / (b.y() - a.y()) + a.x()) in = !in;
        }
    }
    return in;
}

Ribbon Geometry::ribbon(const StrokeData& s, double tolerance) const {
    Ribbon r;
    r.roundCaps = s.texture != Texture::Highlighter;
    const qsizetype n = s.points.size();
    if (n == 0) return r;
    tolerance = std::isfinite(tolerance) ? std::max(tolerance, 1e-4) : 0.1;
    const auto pt = [&](qsizetype i) { const auto& p = s.points[i]; return Pt{p.x, p.y, p.pressure}; };
    const auto knot = [&](const Pt& p) { return Knot{{p.x, p.y}, s.thickness * widthFactor(s.texture, p.pressure) / 2, p.pressure}; };
    double x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
    for (const auto& p : s.points) {
        x0 = std::min(x0, double(p.x)); y0 = std::min(y0, double(p.y)); x1 = std::max(x1, double(p.x)); y1 = std::max(y1, double(p.y));
    }
    // A curve through few points may swing out further than they do. Keep it inside localBounds().
    const double m = 0.25;
    const auto limit = [&](Pt& p) { p.x = std::clamp(p.x, x0 - m, x1 + m); p.y = std::clamp(p.y, y0 - m, y1 + m); };
    std::vector<Knot> k;
    k.reserve(size_t(n) * 2);
    k.push_back(knot(pt(0)));
    for (qsizetype i = 0; i + 1 < n; ++i) {
        const Pt b = pt(i), c = pt(i + 1);
        Pt a, d;
        if (i > 0) a = pt(i - 1);
        if (i + 2 < n) d = pt(i + 2);
        Segment g = segment(i > 0 ? &a : nullptr, b, c, i + 2 < n ? &d : nullptr);
        limit(g.c1); limit(g.c2);
        const int count = pieces(g, tolerance);
        for (int q = 1; q < count; ++q) k.push_back(knot(at(g, double(q) / count)));
        k.push_back(knot(c));
    }
    r.points = strip(k, false, tolerance);
    if (r.points.size() == 1 && !r.roundCaps) {      // a tap with flat ends is a square
        const RibbonPoint p = r.points[0];
        r.points = {p, p};
        r.points[0].center.rx() -= double(p.halfWidth);
        r.points[1].center.rx() += double(p.halfWidth);
    }
    return r;
}

Paths64 parts(const Ribbon& r, double tolerance) {
    Paths64 out;
    addRibbon(r.points, r.roundCaps, r.roundCaps, tolerance, out);
    return out;
}

Paths64 parts(const Object& o, double tolerance) {
    if (const auto* s = o.as<StrokeData>()) return parts(Geometry().ribbon(*s, tolerance / 2), tolerance / 2);
    Paths64 out;
    if (const auto* h = o.as<ShapeData>()) addShape(*h, tolerance, out);
    else if (const auto* f = o.as<FragmentData>()) {
        bool proper = true;
        for (qsizetype i = 0; i < f->rings.size(); ++i) {
            out.push_back(toPath(f->rings[i]));
            const double a = Area(out.back());
            proper = proper && (i == 0 ? a > 0 : a < 0);
        }
        if (!proper) out = Union(out, FillRule::EvenOdd);
    }
    return out;
}

QVector<QPolygonF> Geometry::outline(const Object& o, double tolerance) const {
    if (const auto* f = o.as<FragmentData>()) return f->rings;
    QVector<QPolygonF> out;
    if (!isInk(o.type())) return out;
    tolerance = std::isfinite(tolerance) ? std::max(tolerance, 1e-3) : 0.1;
    PolyTree64 tree;
    Clipper64 c;
    c.PreserveCollinear(false);
    c.AddSubject(parts(o, tolerance));
    c.Execute(ClipType::Union, FillRule::NonZero, tree);
    const auto walk = [&](const auto& self, const PolyPath64& node) -> void {   // each outer ring before its holes
        for (size_t i = 0; i < node.Count(); ++i) {
            const Path64 p = SimplifyPath(node[i]->Polygon(), tolerance * Units * 0.1);
            if (p.size() > 2) out << toRing(p);
            self(self, *node[i]);
        }
    };
    walk(walk, tree);
    return out;
}

bool Geometry::hit(const Object& o, QPointF world, double tolerance) const {
    if (!isInk(o.type())) return false;
    tolerance = std::max(tolerance, 0.0);
    const QPointF p = toLocal(o, world);
    if (!localBounds(o).adjusted(-tolerance - 1, -tolerance - 1, tolerance + 1, tolerance + 1).contains(p)) return false;
    if (const auto* s = o.as<StrokeData>()) {
        const Ribbon r = ribbon(*s, 0.1);
        const qsizetype n = r.points.size();
        if (n == 1) return distance(p, r.points[0].center, r.points[0].center) <= double(r.points[0].halfWidth) + tolerance;
        for (qsizetype i = 1; i < n; ++i) {
            const auto &a = r.points[i - 1], &b = r.points[i];
            const QPointF d = b.center - a.center;
            const double l = std::hypot(d.x(), d.y());
            if (l <= 0) {      // a corner: round on the outside, also in lines with flat ends
                if (distance(p, a.center, a.center) <= double(a.halfWidth) + tolerance) return true;
                continue;
            }
            const double t = QPointF::dotProduct(p - a.center, d) / l, u = std::clamp(t / l, 0.0, 1.0);
            const double half = double(a.halfWidth) + double(b.halfWidth - a.halfWidth) * u;
            const bool flat = !r.roundCaps && (t < 0 || t > l);
            const double away = flat ? std::hypot(t < 0 ? t : t - l, std::max(0.0, std::abs(cross(d, p - a.center)) / l - half))
                                     : distance(p, a.center, b.center) - half;
            if (away <= tolerance) return true;
        }
        return false;
    }
    // The gaps of a dashed line belong to it, or it would be hard to take hold of.
    const auto rings = outline(solid(o), 0.1);
    if (inside(rings, p)) return true;
    for (const auto& r : rings)
        for (qsizetype i = 0, n = r.size(), j = n - 1; i < n; j = i++) if (distance(p, r[j], r[i]) <= tolerance) return true;
    return false;
}

}  // namespace wb::ink
