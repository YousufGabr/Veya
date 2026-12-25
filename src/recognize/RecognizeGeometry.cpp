#include "RecognizeGeometry.h"
#include <algorithm>
#include <utility>

namespace wb::geo {

QPointF turned(QPointF p, double deg) {
    const double r = radians(deg), c = std::cos(r), s = std::sin(r);
    return {p.x() * c - p.y() * s, p.x() * s + p.y() * c};
}
double angleBetween(QPointF a, QPointF b) { return degrees(std::abs(std::atan2(cross(a, b), dot(a, b)))); }
double wrapped(double deg, double period) {
    deg = std::fmod(deg, period);
    if (deg > period / 2) deg -= period;
    if (deg <= -period / 2) deg += period;
    return deg;
}

double length(const Points& p) {
    double l = 0;
    for (qsizetype i = 1; i < p.size(); ++i) l += dist(p[i - 1], p[i]);
    return l;
}
double diagonal(const Points& p) {
    if (p.isEmpty()) return 0;
    QPointF a = p.first(), b = a;
    for (const auto& q : p) {
        a = {std::min(a.x(), q.x()), std::min(a.y(), q.y())};
        b = {std::max(b.x(), q.x()), std::max(b.y(), q.y())};
    }
    return dist(a, b);
}
double signedArea(const Points& p) {
    double a = 0;
    for (qsizetype i = 0, n = p.size(); i < n; ++i) a += cross(p[i] - p[0], p[(i + 1) % n] - p[0]);
    return a / 2;
}
double segmentDistance(QPointF p, QPointF a, QPointF b) {
    const QPointF d = b - a;
    const double l = dot(d, d);
    return dist(p, l > 0 ? a + d * std::clamp(dot(p - a, d) / l, 0.0, 1.0) : a);
}
double outlineDistance(QPointF p, const Points& c, bool closed) {
    double best = c.isEmpty() ? INFINITY : dist(p, c[0]);
    for (qsizetype i = 1; i < c.size(); ++i) best = std::min(best, segmentDistance(p, c[i - 1], c[i]));
    if (closed && c.size() > 2) best = std::min(best, segmentDistance(p, c.last(), c.first()));
    return best;
}
Points resampled(const Points& p, int n) {
    Points out;
    out.reserve(n);
    const double total = length(p);
    if (p.size() < 2 || total <= 0 || n < 2) return out;
    const double step = total / (n - 1);
    double done = 0;
    qsizetype i = 1;
    for (int k = 0; k < n - 1; ++k) {
        const double want = k * step;
        double seg = dist(p[i - 1], p[i]);
        while (done + seg < want && i + 1 < p.size()) { done += seg; ++i; seg = dist(p[i - 1], p[i]); }
        out << (seg > 0 ? p[i - 1] + (p[i] - p[i - 1]) * std::min(1.0, (want - done) / seg) : p[i]);
    }
    out << p.last();
    return out;
}
QVector<int> corners(const Points& p, double tolerance) {
    if (p.size() < 2) return {};
    QVector<char> keep(p.size(), 0);
    keep.first() = keep.last() = 1;
    QVector<std::pair<int, int>> open{{0, int(p.size()) - 1}};
    while (!open.isEmpty()) {
        const auto [a, b] = open.takeLast();
        double far = tolerance;
        int at = -1;
        for (int i = a + 1; i < b; ++i) {
            const double d = segmentDistance(p[i], p[a], p[b]);
            if (d > far) { far = d; at = i; }
        }
        if (at < 0) continue;
        keep[at] = 1;
        open << std::pair{a, at} << std::pair{at, b};
    }
    QVector<int> out;
    for (int i = 0; i < keep.size(); ++i) if (keep[i]) out << i;
    return out;
}
Axis fitAxis(const QPointF* p, int n) {
    Axis r;
    if (n < 1) return r;
    for (int i = 0; i < n; ++i) r.centre += p[i];
    r.centre /= n;
    double xx = 0, xy = 0, yy = 0;
    for (int i = 0; i < n; ++i) {
        const QPointF d = p[i] - r.centre;
        xx += d.x() * d.x(); xy += d.x() * d.y(); yy += d.y() * d.y();
    }
    const double angle = 0.5 * std::atan2(2 * xy, xx - yy);
    r.dir = {std::cos(angle), std::sin(angle)};
    if (dot(p[n - 1] - p[0], r.dir) < 0) r.dir = -r.dir;
    r.meanSquare = std::max(0.0, (xx + yy) / 2 - std::hypot((xx - yy) / 2, xy)) / n;
    return r;
}

}  // namespace wb::geo
