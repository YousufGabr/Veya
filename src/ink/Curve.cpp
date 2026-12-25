#include "Curve.h"
#include "InkTuning.h"

namespace wb::ink {

double widthFactor(Texture t, double p) {
    const auto r = tuning::widthRange(t);
    p = std::clamp(p, 0.0, 1.0);
    if constexpr (tuning::PressureGamma != 1.0) {   // keeps 0, 0.5 and 1 where they are
        const double g = tuning::PressureGamma;
        p = p < 0.5 ? std::pow(p * 2, g) / 2 : 1 - std::pow((1 - p) * 2, 1 / g) / 2;
    }
    return p < 0.5 ? r.min + (1 - r.min) * p * 2 : 1 + (r.max - 1) * (p - 0.5) * 2;
}

Segment segment(const Pt* a, const Pt& b, const Pt& c, const Pt* d) {
    Segment s{b, {}, {}, c};
    const double d2 = std::sqrt(dist(b, c));           // centripetal: square root of the distance
    const double d1 = a ? std::sqrt(dist(*a, b)) : 0, d3 = d ? std::sqrt(dist(c, *d)) : 0;
    const auto handle = [](const Pt& prev, const Pt& mid, const Pt& next, double u, double v) {
        // From the point mid towards next. u, v: parameter distances to prev and next.
        const double k = 3 * u * (u + v), m = 2 * u * u + 3 * u * v + v * v;
        return Pt{(u * u * next.x - v * v * prev.x + m * mid.x) / k, (u * u * next.y - v * v * prev.y + m * mid.y) / k, 0};
    };
    const double tiny = 1e-6 * (1 + d2);
    s.c1 = a && d1 > tiny ? handle(*a, b, c, d1, d2) : Pt{b.x + (c.x - b.x) / 3, b.y + (c.y - b.y) / 3, 0};
    s.c2 = d && d3 > tiny ? handle(*d, c, b, d3, d2) : Pt{c.x + (b.x - c.x) / 3, c.y + (b.y - c.y) / 3, 0};
    return s;
}

int pieces(const Segment& s, double tolerance) {
    const double u = std::hypot(s.a.x - 2 * s.c1.x + s.c2.x, s.a.y - 2 * s.c1.y + s.c2.y);
    const double v = std::hypot(s.c1.x - 2 * s.c2.x + s.b.x, s.c1.y - 2 * s.c2.y + s.b.y);
    const double n = std::sqrt(0.75 * std::max(u, v) / std::max(tolerance, 1e-6));
    return n <= 1 ? 1 : n >= 64 ? 64 : int(std::ceil(n));
}

Pt at(const Segment& s, double t) {
    const double m = 1 - t, a = m * m * m, b = 3 * m * m * t, c = 3 * m * t * t, d = t * t * t;
    return {a * s.a.x + b * s.c1.x + c * s.c2.x + d * s.b.x, a * s.a.y + b * s.c1.y + c * s.c2.y + d * s.b.y,
            s.a.pressure + (s.b.pressure - s.a.pressure) * t};
}

namespace {
struct Offset { double away, along; };   // distance to a straight piece and position on it, 0 to 1
Offset offset(const Pt& p, const Pt& a, const Pt& b) {
    const double dx = b.x - a.x, dy = b.y - a.y, l = dx * dx + dy * dy;
    const double t = l > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / l, 0.0, 1.0) : 0;
    return {std::hypot(p.x - a.x - dx * t, p.y - a.y - dy * t), t};
}
}  // namespace

QVector<InkPoint> simplified(const QVector<InkPoint>& in, Texture texture, double thickness, double tolerance, double maxGap) {
    const qsizetype n = in.size();
    if (n < 3) return in;
    std::vector<Pt> p(n);
    std::vector<double> half(n);
    for (qsizetype i = 0; i < n; ++i) {
        p[i] = {in[i].x, in[i].y, in[i].pressure};
        half[i] = thickness * widthFactor(texture, in[i].pressure) / 2;
    }
    std::vector<char> keep(n, 0);
    keep[0] = keep[n - 1] = 1;

    // First guess: straight pieces (Ramer-Douglas-Peucker), also for the width.
    std::vector<std::pair<qsizetype, qsizetype>> todo{{0, n - 1}};
    while (!todo.empty()) {
        const auto [a, b] = todo.back();
        todo.pop_back();
        if (b - a < 2) continue;
        double worst = 0;
        qsizetype k = a;
        for (qsizetype i = a + 1; i < b; ++i) {
            const auto o = offset(p[i], p[a], p[b]);
            const double e = std::max(o.away, std::abs(half[i] - half[a] - (half[b] - half[a]) * o.along));
            if (e > worst) { worst = e; k = i; }
        }
        // Curves bend out towards the dropped points, so a coarser guess than the tolerance is fine here.
        if (worst <= tolerance * 2.5 && dist(p[a], p[b]) <= maxGap) continue;
        if (worst <= tolerance * 2.5) k = (a + b) / 2;
        keep[k] = 1;
        todo.push_back({a, k});
        todo.push_back({k, b});
    }

    // Then compare the real curve with the line, and put points back where it is too far away.
    std::vector<qsizetype> kept;
    std::vector<Pt> curve;
    std::vector<char> good(n, 0);                       // pieces (by first index) that need no more checks
    for (bool changed = true; changed;) {
        changed = false;
        kept.clear();
        for (qsizetype i = 0; i < n; ++i) if (keep[i]) kept.push_back(i);
        const qsizetype m = qsizetype(kept.size());
        std::vector<char> dirty(m, 0);
        for (qsizetype k = 0; k + 1 < m; ++k) {
            const qsizetype a = kept[k], b = kept[k + 1];
            if (good[a] || b - a < 2) continue;
            const Segment s = segment(k > 0 ? &p[kept[k - 1]] : nullptr, p[a], p[b], k + 2 < m ? &p[kept[k + 2]] : nullptr);
            const int c = std::max(4, pieces(s, tolerance / 4));
            curve.clear();
            for (int q = 0; q <= c; ++q) curve.push_back(at(s, double(q) / c));
            double worst = 0;
            qsizetype where = (a + b) / 2;
            size_t from = 0;
            for (qsizetype i = a + 1; i < b; ++i) {     // the line's points against the curve
                double best = INFINITY, w = 0;
                size_t next = from;
                for (size_t q = from; q + 1 < curve.size(); ++q) {
                    const auto o = offset(p[i], curve[q], curve[q + 1]);
                    if (o.away < best) { best = o.away; next = q; w = curve[q].pressure + (curve[q + 1].pressure - curve[q].pressure) * o.along; }
                }
                from = next;
                const double e = std::max(best, std::abs(thickness * widthFactor(texture, w) / 2 - half[i]));
                if (e > worst) { worst = e; where = i; }
            }
            for (size_t q = 1; q + 1 < curve.size(); ++q) {   // and the curve against the line
                double best = INFINITY;
                qsizetype near = a + 1;
                for (qsizetype i = a; i < b; ++i) {
                    const auto o = offset(curve[q], p[i], p[i + 1]);
                    if (o.away < best) { best = o.away; near = std::clamp(o.along < 0.5 ? i : i + 1, a + 1, b - 1); }
                }
                if (best > worst) { worst = best; where = near; }
            }
            if (worst <= tolerance) { good[a] = 1; continue; }
            keep[where] = 1;
            changed = true;
            for (qsizetype j = std::max<qsizetype>(0, k - 1); j <= std::min(m - 1, k + 1); ++j) dirty[j] = 1;
        }
        for (qsizetype k = 0; k < m; ++k) if (dirty[k]) good[kept[k]] = 0;   // neighbours bend differently now
    }
    QVector<InkPoint> out;
    out.reserve(qsizetype(kept.size()));
    for (qsizetype i = 0; i < n; ++i) if (keep[i]) out << in[i];
    return out;
}

}  // namespace wb::ink
