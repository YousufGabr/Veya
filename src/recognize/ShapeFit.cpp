#include "ShapeFit.h"
#include "RecognizeTuning.h"
#include <algorithm>
#include <array>
#include <numeric>

namespace wb::fit {
using namespace geo;
using namespace tuning;
namespace {

constexpr int N = Samples;

// ---------------------------------------------------------------- preparing

// A short piece at the start that turns sharply is a slip of the pen while touching down.
qsizetype hookEnd(const Points& p, double total) {
    const double reach = total * HookLength;
    double l = 0, sharpest = HookAngle;
    qsizetype cut = 0;
    for (qsizetype i = 1; i + 1 < p.size(); ++i) {
        l += dist(p[i - 1], p[i]);
        if (l > reach) break;
        if (l < total * HookMin) continue;
        double ahead = 0;
        qsizetype j = i;
        while (j + 1 < p.size() && ahead < reach) { ahead += dist(p[j], p[j + 1]); ++j; }
        const double turn = angleBetween(p[i] - p[0], p[j] - p[i]);
        if (turn > sharpest) { sharpest = turn; cut = i; }
    }
    return cut;
}
Points withoutHooks(Points p) {
    const double total = length(p);
    for (int end = 0; end < 2; ++end) {
        p.remove(0, hookEnd(p, total));
        std::reverse(p.begin(), p.end());
    }
    return p;
}

// Cuts off what was drawn past the meeting point of start and end.
Points withoutOverlap(const Points& p, Points& rest) {
    const Points s = resampled(p, 2 * N);
    if (s.size() < 2 * N) return p;
    const int reach = int(OverlapTrim * 2 * N);
    const double step = length(p) / (2 * N - 1);
    double best = INFINITY;
    int from = 0, to = 2 * N - 1;
    for (int i = 0; i <= reach; ++i) for (int j = 2 * N - 1; j >= 2 * N - 1 - reach; --j) {
        const int cut = i + 2 * N - 1 - j;
        if (cut > reach) break;
        const double cost = dist(s[i], s[j]) + 0.12 * step * cut;
        if (cost < best) { best = cost; from = i; to = j; }
    }
    rest = s.mid(0, from) + s.mid(to + 1);
    return s.mid(from, to - from + 1);
}

// ---------------------------------------------------------------- ellipse

struct EllipseParameters { QPointF centre; double a = 0, b = 0, angle = 0; };  // angle in radians

double ellipseDistance(const EllipseParameters& e, QPointF p) {
    const double c = std::cos(e.angle), s = std::sin(e.angle);
    const QPointF d = p - e.centre;
    const double x = (d.x() * c + d.y() * s) / e.a, y = (-d.x() * s + d.y() * c) / e.b;
    const double slope = 2 * std::hypot(x / e.a, y / e.b);
    return slope > 1e-12 ? (x * x + y * y - 1) / std::max(slope, 1.0 / std::max(e.a, e.b)) : -std::min(e.a, e.b);
}

std::optional<EllipseParameters> fitEllipse(const Points& p, double size) {
    // Start: the ellipse with the same area moments as the outline.
    double area = 0, mx = 0, my = 0, xx = 0, xy = 0, yy = 0;
    const QPointF o = p[0];
    for (qsizetype i = 0; i < p.size(); ++i) {
        const QPointF a = p[i] - o, b = p[(i + 1) % p.size()] - o;
        const double w = cross(a, b);
        area += w / 2;
        mx += w * (a.x() + b.x()) / 6; my += w * (a.y() + b.y()) / 6;
        xx += w * (a.x() * a.x() + a.x() * b.x() + b.x() * b.x()) / 12;
        yy += w * (a.y() * a.y() + a.y() * b.y() + b.y() * b.y()) / 12;
        xy += w * (2 * a.x() * a.y() + a.x() * b.y() + b.x() * a.y() + 2 * b.x() * b.y()) / 24;
    }
    if (std::abs(area) < size * size * 0.005) return {};
    mx /= area; my /= area;
    xx = xx / area - mx * mx; yy = yy / area - my * my; xy = xy / area - mx * my;
    const double mean = (xx + yy) / 2, spread = std::hypot((xx - yy) / 2, xy);
    if (mean - spread <= 0) return {};
    EllipseParameters e{o + QPointF(mx, my), 2 * std::sqrt(mean + spread), 2 * std::sqrt(mean - spread),
                        0.5 * std::atan2(2 * xy, xx - yy)};

    // Improve it with a few damped least-squares steps.
    const auto with = [&](const std::array<double, 5>& d) {
        return EllipseParameters{e.centre + QPointF(d[0], d[1]), e.a + d[2], e.b + d[3], e.angle + d[4] / size};
    };
    const auto cost = [&](const EllipseParameters& q) {
        double c = 0;
        for (const auto& pt : p) { const double r = ellipseDistance(q, pt); c += r * r; }
        return c;
    };
    double now = cost(e), damping = 1e-3;
    for (int round = 0; round < 10; ++round) {
        double m[5][6] = {};
        const double h = size * 1e-5;
        std::array<EllipseParameters, 5> moved;
        for (int k = 0; k < 5; ++k) { std::array<double, 5> d{}; d[size_t(k)] = h; moved[size_t(k)] = with(d); }
        for (const auto& pt : p) {
            const double r = ellipseDistance(e, pt);
            double g[5];
            for (int k = 0; k < 5; ++k) g[k] = (ellipseDistance(moved[size_t(k)], pt) - r) / h;
            for (int i = 0; i < 5; ++i) {
                for (int j = 0; j < 5; ++j) m[i][j] += g[i] * g[j];
                m[i][5] -= g[i] * r;
            }
        }
        for (int i = 0; i < 5; ++i) m[i][i] += damping * m[i][i] + 1e-9;
        for (int i = 0; i < 5; ++i) for (int r = 0; r < 5; ++r) {     // positive definite: no pivoting needed
            if (r == i) continue;
            const double f = m[r][i] / m[i][i];
            for (int c = i; c < 6; ++c) m[r][c] -= f * m[i][c];
        }
        std::array<double, 5> d;
        for (int i = 0; i < 5; ++i) d[size_t(i)] = m[i][5] / m[i][i];
        const EllipseParameters next = with(d);
        const double then = next.a > size * 0.01 && next.b > size * 0.01 ? cost(next) : INFINITY;
        if (!(then < now)) { damping *= 10; if (damping > 1e3) break; continue; }
        const bool done = now - then < 1e-6 * now;
        e = next; now = then; damping = std::max(damping / 10, 1e-6);
        if (done) break;
    }
    return e;
}

Fit ellipse(const Points& p, double size, double area) {
    Fit f;
    const auto e = fitEllipse(p, size);
    if (!e) return f;
    if (std::abs(e->a * e->b * 3.14159265 / area - 1) > MaxAreaMismatch) return f;
    double sum = 0;
    for (const auto& q : p) sum += std::abs(ellipseDistance(*e, q));
    if (sum / double(p.size()) > EllipseMaxError * std::min(e->a, e->b)) return f;
    f.score = sum / double(p.size()) / size;
    f.shape = ShapeKind::Ellipse;
    f.origin = e->centre;
    double a = e->a, b = e->b, angle = degrees(e->angle);
    const double ratio = std::max(a, b) / std::min(a, b);
    if (ratio < EqualSides) {
        a = b = std::sqrt(a * b);
        angle = 0;
    } else {
        angle = wrapped(angle, 180);
        if (std::abs(angle) > 45) { std::swap(a, b); angle = wrapped(angle + 90, 180); }
        if (std::abs(angle) <= SnapEllipse) angle = 0;
    }
    f.kind = ratio < EqualSides ? Kind::Circle : Kind::Ellipse;
    f.vertices = {{a, b}};
    f.rotation = angle;
    return f;
}

// ---------------------------------------------------------------- polygons

// Splits the closed line into 3 to 6 nearly straight parts with the least total squared distance.
class Splitter {
public:
    explicit Splitter(const Points& p) : m_p(p), n(int(p.size())) {
        m_sums.resize(size_t(2 * n + 1));
        for (int i = 0; i < 2 * n; ++i) {
            const QPointF q = p[i % n] - p[0];
            m_sums[size_t(i + 1)] = m_sums[size_t(i)];
            auto& s = m_sums[size_t(i + 1)];
            s.x += q.x(); s.y += q.y(); s.xx += q.x() * q.x(); s.xy += q.x() * q.y(); s.yy += q.y() * q.y();
        }
        m_cost.assign(size_t(n) * size_t(n + 1), 0.f);
        for (int i = 0; i < n; ++i) for (int l = 1; l <= n; ++l) m_cost[size_t(i * (n + 1) + l)] = float(compute(i, i + l));
        run();
    }
    QVector<int> breaks(int sides) const { return m_breaks[size_t(sides)]; }

private:
    static constexpr int MinStep = 3, MaxSides = 6;
    struct Sums { double x = 0, y = 0, xx = 0, xy = 0, yy = 0; };
    const Points& m_p;
    int n;
    std::vector<Sums> m_sums;
    std::vector<float> m_cost;
    std::array<QVector<int>, MaxSides + 1> m_breaks;

    double compute(int i, int j) const {
        const Sums &a = m_sums[size_t(i)], &b = m_sums[size_t(j + 1 > 2 * n ? 2 * n : j + 1)];
        const double c = j - i + 1, x = b.x - a.x, y = b.y - a.y;
        const double xx = b.xx - a.xx - x * x / c, yy = b.yy - a.yy - y * y / c, xy = b.xy - a.xy - x * y / c;
        return std::max(0.0, (xx + yy) / 2 - std::hypot((xx - yy) / 2, xy));
    }
    float cost(int i, int j) const { return m_cost[size_t((i % n) * (n + 1) + j - i)]; }

    void run() {
        std::array<float, MaxSides + 1> best;
        best.fill(INFINITY);
        std::vector<float> d(size_t((MaxSides + 1) * (n + 1)));
        std::vector<int> from(d.size());
        // No side is longer than half the outline, so there is a corner in the first half.
        for (int start = 0; start < n / 2; ++start) {
            std::fill(d.begin(), d.end(), INFINITY);
            d[0] = 0;
            for (int k = 1; k <= MaxSides; ++k) for (int j = k * MinStep; j <= n; ++j) {
                float least = INFINITY;
                int at = 0;
                for (int i = (k - 1) * MinStep; i <= j - MinStep; ++i) {
                    const float before = d[size_t((k - 1) * (n + 1) + i)];
                    if (before >= least) continue;
                    const float c = before + cost(start + i, start + j);
                    if (c < least) { least = c; at = i; }
                }
                d[size_t(k * (n + 1) + j)] = least;
                from[size_t(k * (n + 1) + j)] = at;
            }
            for (int k = 3; k <= MaxSides; ++k) {
                const float c = d[size_t(k * (n + 1) + n)];
                if (c >= best[size_t(k)]) continue;
                best[size_t(k)] = c;
                QVector<int> b;
                for (int j = n, s = k; s > 0; --s) { j = from[size_t(s * (n + 1) + j)]; b.prepend(start + j); }
                m_breaks[size_t(k)] = b;
            }
        }
    }
};

// Straight lines through the sides, crossed with each other: rounded corners become sharp again.
std::optional<Points> cornersFrom(const Points& p, const QVector<int>& breaks, double size) {
    const int n = int(p.size()), sides = int(breaks.size());
    std::vector<Axis> axes;
    double sideLengths = 0;
    for (int k = 0; k < sides; ++k) {
        const int a = breaks[k], b = k + 1 < sides ? breaks[k + 1] : breaks[0] + n;
        int trim = (b - a) / 5;
        if (b - a - 2 * trim < 2) trim = 0;
        Points part;
        for (int i = a + trim; i <= b - trim; ++i) part << p[i % n];
        axes.push_back(fitAxis(part.constData(), int(part.size())));
        const double l = dist(p[a % n], p[b % n]);
        if (std::sqrt(axes.back().meanSquare) > MaxSideBend * std::max(l, size * 0.05)) return {};
        sideLengths += l;
    }
    Points v(sides);
    for (int k = 0; k < sides; ++k) {
        const Axis &a = axes[size_t((k + sides - 1) % sides)], &b = axes[size_t(k)];
        const double turn = angleBetween(a.dir, b.dir);
        if (turn < MinCornerTurn || turn > MaxCornerTurn) return {};
        v[k] = a.centre + a.dir * (cross(b.centre - a.centre, b.dir) / cross(a.dir, b.dir));
        if (dist(v[k], p[breaks[k] % n]) > 0.16 * size) return {};
    }
    const double whole = signedArea(v) > 0 ? 1 : -1;
    for (int k = 0; k < sides; ++k) {
        const QPointF a = v[(k + 1) % sides] - v[k], b = v[(k + 2) % sides] - v[(k + 1) % sides];
        if (cross(a, b) * whole <= 0 || dot(a, axes[size_t(k)].dir) <= 0) return {};   // bent inwards or crossing
        if (norm(a) < MinSideShare * sideLengths) return {};
    }
    return v;
}

Fit polygon(const Points& p, const Splitter& splitter, int sides, double size, double area) {
    Fit f;
    const auto breaks = splitter.breaks(sides);
    if (breaks.size() != sides) return f;
    const auto v = cornersFrom(p, breaks, size);
    if (!v || std::abs(std::abs(signedArea(*v)) / area - 1) > MaxAreaMismatch) return f;
    double sum = 0;
    for (const auto& q : p) sum += outlineDistance(q, *v, true);
    f.score = sum / double(p.size()) / size + CornerPenalty * (sides - 3);
    if (sides > 4) f.score *= ManyCorners;           // a rough circle is nearly one of them
    if (sides > 4) {                                 // they become regular, which these are too far from
        double least = INFINITY, most = 0;
        for (int i = 0; i < sides; ++i) { const double l = dist((*v)[i], (*v)[(i + 1) % sides]); least = std::min(least, l); most = std::max(most, l); }
        if (most > RegularSides * least) return {};
    }
    f.vertices = *v;
    f.kind = sides == 3 ? Kind::Triangle : sides == 4 ? Kind::Quad : sides == 5 ? Kind::Pentagon : Kind::Hexagon;
    return f;
}

}  // namespace

// ---------------------------------------------------------------- public

Points prepared(const Points& raw) {
    Points finite;
    for (const auto& q : raw) if (std::isfinite(q.x()) && std::isfinite(q.y())) finite << q;
    const double size = diagonal(finite);
    if (finite.size() < 2 || size <= 0) return {};
    // Trembling while holding: the last points that stay near their average are one point.
    const qsizetype few = std::min<qsizetype>(TailPoints, finite.size() / 8 + 1);
    const QPointF end = std::accumulate(finite.end() - few, finite.end(), QPointF()) / double(few);
    qsizetype last = finite.size() - 1;
    while (last > 0 && dist(finite[last - 1], end) < size * TailRadius) --last;
    QPointF mean;
    for (qsizetype i = last; i < finite.size(); ++i) mean += finite[i];
    mean /= double(finite.size() - last);
    Points out;
    for (qsizetype i = 0; i < last; ++i)
        if (out.isEmpty() || dist(out.last(), finite[i]) > size * 0.003) out << finite[i];
    if (out.isEmpty() || dist(out.last(), mean) > size * 0.003) out << mean;
    return out;
}

Fit line(const Points& raw) {
    Fit f;
    const Points p = resampled(withoutHooks(raw), N);
    if (p.isEmpty()) return f;
    const QPointF a = p.first(), b = p.last(), dir = unit(b - a);
    const double l = dist(a, b);
    if (l <= 0 || length(resampled(p, N / 3)) > LineMaxDetour * l) return f;
    double sum = 0;
    for (const auto& q : p) {
        const double d = std::abs(cross(q - a, dir));
        if (d > LineMaxDeviation * l) return f;
        sum += d;
    }
    f.kind = Kind::Line;
    f.shape = ShapeKind::Line;
    f.score = sum / N / l;
    f.vertices = {a, b};
    return f;
}

Fit closedShape(const Points& raw) {
    const Points clean = withoutHooks(raw);
    Points rest;
    const Points cut = withoutOverlap(clean, rest);
    if (cut.size() < 3 || dist(cut.first(), cut.last()) >= ClosedGap * length(cut)) return {};
    const Points p = resampled(cut, N);
    if (p.isEmpty()) return {};
    const double size = diagonal(p), area = std::abs(signedArea(p));
    if (area < size * size * 0.02) return {};
    const Fit star = fit::star(p, size);
    // Seen from the middle, the line goes around exactly once, without much back and forth. An "8" does not.
    const QPointF centre = std::accumulate(p.begin(), p.end(), QPointF()) / N;
    double around = 0, moved = 0;
    for (int i = 0; i < N; ++i) {
        const QPointF a = p[i] - centre, b = p[(i + 1) % N] - centre;
        const double turn = std::atan2(cross(a, b), dot(a, b));
        around += turn; moved += std::abs(turn);
    }
    if (std::abs(std::abs(around) - 6.2831853) > 0.1 || moved > MaxTurning * 6.2831853) return star;

    Fit fits[7];
    fits[0] = ellipse(p, size, area);
    const Splitter splitter(p);
    for (int sides = 3; sides <= 6; ++sides) fits[sides - 2] = polygon(p, splitter, sides, size, area);
    fits[5] = star;
    fits[6] = heart(p, size);
    // The nearest shape wins, however near the second one is.
    std::sort(std::begin(fits), std::end(fits), [](const Fit& a, const Fit& b) { return a.score < b.score; });
    if (fits[0].score > MaxError) return {};
    Fit& f = fits[0];
    // Going too far follows the shape. A line that runs into it is something else, like the start of an "e".
    double total = 0, most = 0;
    Points round;
    for (const auto& q : f.vertices) round << f.origin + turned(q, f.rotation);
    if (f.shape == ShapeKind::Ellipse) {
        round.clear();
        for (int i = 0; i < 64; ++i)
            round << f.origin + turned({f.vertices[0].x() * std::cos(i * 0.0981747704),
                                        f.vertices[0].y() * std::sin(i * 0.0981747704)}, f.rotation);
    }
    for (const auto& q : rest) { const double d = outlineDistance(q, round, true); total += d; most = std::max(most, d); }
    if (total > OverlapMean * size * double(rest.size()) || most > OverlapMax * size) return {};
    if (f.kind != Kind::Star && f.kind != Kind::Heart && f.shape == ShapeKind::Polygon) tidyPolygon(f);
    return f;
}

Fit best(const Points& raw, qint64 endUs, const std::optional<PreviousLine>& previous) {
    const Points p = prepared(raw);
    if (p.size() < 2 || diagonal(p) < MinSize) return {};
    if (previous && endUs >= previous->endedUs
        && endUs - previous->endedUs <= SeparateHeadUs + SeparateHeadHoldUs) {
        if (Fit f = headOnLine(p, *previous); f.kind != Kind::None) return f;
    }
    // These exclude each other: a line has no barbs, an arrow is open, a closed shape has an area.
    if (Fit f = line(p); f.kind != Kind::None) return f;
    Fit a = arrow(p), c = closedShape(p);
    if (a.kind == Kind::None) return c;
    if (c.kind == Kind::None) return a;
    return a.score < c.score ? a : c;
}

}  // namespace wb::fit
