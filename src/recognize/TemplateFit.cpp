// Stars and hearts: finds the size, place and angle at which a model lies best on the drawing.
#include "RecognizeTuning.h"
#include "ShapeFit.h"
#include <algorithm>
#include <complex>

namespace wb::fit {
using namespace geo;
using namespace tuning;
namespace {

using Complex = std::complex<double>;
Complex complex(QPointF p) { return {p.x(), p.y()}; }
QPointF point(Complex c) { return {c.real(), c.imag()}; }

struct Placed {
    Complex by, at;                  // point on the board = by * point of the model + at
    double error = INFINITY;         // average distance, on the board
    QPointF map(QPointF p) const { return point(by * complex(p) + at); }
};

QPointF nearest(QPointF p, const Points& closed) {
    QPointF best;
    double least = INFINITY;
    for (qsizetype i = 0; i < closed.size(); ++i) {
        const QPointF a = closed[i], d = closed[(i + 1) % closed.size()] - a;
        const double l = dot(d, d), t = l > 0 ? std::clamp(dot(p - a, d) / l, 0.0, 1.0) : 0;
        const QPointF q = a + d * t;
        if (const double e = dot(p - q, p - q); e < least) { least = e; best = q; }
    }
    return best;
}

// The best turn, size and place that brings the points from to the points to
Placed match(const std::vector<Complex>& from, const std::vector<Complex>& to) {
    const double n = double(from.size());
    Complex a, b, c;
    for (size_t i = 0; i < from.size(); ++i) { a += from[i] / n; b += to[i] / n; }
    double all = 0;
    for (size_t i = 0; i < from.size(); ++i) { c += std::conj(from[i] - a) * (to[i] - b); all += std::norm(from[i] - a); }
    Placed p;
    p.by = all > 0 ? c / all : Complex(1);
    p.at = b - p.by * a;
    return p;
}

Placed place(const Points& drawn, const Points& model) {
    Points closed = model;
    closed << model.first();
    const int n = int(drawn.size());
    const Points even = resampled(closed, n + 1);
    if (even.size() != n + 1) return {};
    std::vector<Complex> to(static_cast<size_t>(n)), from(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) to[size_t(i)] = complex(drawn[i]);
    // The drawing may begin anywhere on the outline, in either direction.
    Placed best;
    double most = -1;
    Complex mean, middleOf;
    for (int i = 0; i < n; ++i) { mean += to[size_t(i)] / double(n); middleOf += complex(even[i]) / double(n); }
    int start = 0, way = 1;
    for (const int w : {1, -1}) for (int k = 0; k < n; k += 2) {
        Complex c;
        for (int i = 0; i < n; i += 2) c += std::conj(complex(even[((k + w * i) % n + n) % n]) - middleOf) * (to[size_t(i)] - mean);
        if (std::norm(c) > most) { most = std::norm(c); start = k; way = w; }
    }
    for (int i = 0; i < n; ++i) from[size_t(i)] = complex(even[((start + way * i) % n + n) % n]);
    best = match(from, to);
    // The sides of a drawing are never equally long, so every point moves to the nearest one of the model.
    for (int round = 0; round < 12; ++round) {
        if (std::abs(best.by) < 1e-9) return {};
        for (int i = 0; i < n; ++i) from[size_t(i)] = complex(nearest(point((to[size_t(i)] - best.at) / best.by), model));
        best = match(from, to);
    }
    if (std::abs(best.by) < 1e-9) return {};
    double there = 0, back = 0;
    Points onBoard;
    for (const auto& p : model) onBoard << best.map(p);
    for (const auto& p : drawn) there += dist(p, nearest(p, onBoard)) / n;
    for (int i = 0; i < n; ++i) { const QPointF q = best.map(even[i]); back += dist(q, nearest(q, drawn)) / n; }
    best.error = std::max(there, back);
    return best;
}

Points starOutline(double inner) {
    Points p;
    for (int i = 0; i < 10; ++i) p << turned({0, i % 2 ? -inner : -1.0}, 36 * i);
    return p;
}
constexpr double StarInner = 0.381966;     // the sides of opposite points lie on one line

// Notch at 0, tip at (0, 1). OneNote's heart, as two curves for each half.
Points heartOutline() {
    static const QPointF c[7] = {{0, 0}, {.0818, -.3581}, {.692, -.4737}, {.7068, -.0061}, {.6858, .4376}, {.3022, .7295}, {0, 1}};
    Points half;
    for (int part = 0; part < 2; ++part) for (int i = 0; i < 24; ++i) {
        const double t = i / 24.0, u = 1 - t;
        const QPointF* q = c + 3 * part;
        half << q[0] * (u * u * u) + q[1] * (3 * u * u * t) + q[2] * (3 * u * t * t) + q[3] * (t * t * t);
    }
    Points p = half;
    p << QPointF(0, 1);
    for (qsizetype i = half.size() - 1; i > 0; --i) p << QPointF(-half[i].x(), half[i].y());
    return p;
}

double angleOf(const Placed& p) { return degrees(std::arg(p.by)); }

}  // namespace

Fit star(const Points& outline, double size) {
    static const Points models[] = {starOutline(0.25), starOutline(StarInner), starOutline(0.5), [] {
        Points p;                                    // drawn in five lines that cross each other
        for (int i = 0; i < 5; ++i) p << turned({0, -1}, 144 * i);
        return p;
    }()};
    Placed best;
    for (const auto& m : models) if (const Placed p = place(outline, m); p.error < best.error) best = p;
    Fit f;
    if (best.error > TemplateMaxError * size) return f;
    double angle = wrapped(angleOf(best), 72);       // the points are alike
    if (const double off = wrapped(angle, 36); std::abs(off) <= SnapStar) angle -= off;
    f.kind = Kind::Star;
    f.score = best.error / size;
    f.origin = point(best.at);
    f.rotation = 0;
    for (const auto& p : starOutline(StarInner)) f.vertices << turned(p * std::abs(best.by), angle);
    return f;
}

Fit heart(const Points& outline, double size) {
    static const Points model = heartOutline();
    const Placed p = place(outline, model);
    Fit f;
    if (p.error > TemplateMaxError * size) return f;
    const QPointF notch = p.map({0, 0});
    double reach = INFINITY;
    for (const auto& q : outline) reach = std::min(reach, dist(q, notch));
    if (reach > NotchReach * std::abs(p.by)) return f;
    double angle = angleOf(p);
    if (const double off = wrapped(angle, 90); std::abs(off) <= SnapEllipse) angle -= off;
    f.kind = Kind::Heart;
    f.score = p.error / size;
    const QPointF centre = p.map({0, 0.35});         // turns around its middle
    f.origin = centre;
    f.rotation = angle;
    for (const auto& q : model) f.vertices << (q - QPointF(0, 0.35)) * std::abs(p.by);
    return f;
}

}  // namespace wb::fit
