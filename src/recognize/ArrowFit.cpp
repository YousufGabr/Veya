// Arrows: a straight shaft with two barbs at one or both ends, drawn in any order.
#include "RecognizeTuning.h"
#include "ShapeFit.h"
#include <algorithm>

namespace wb::fit {
using namespace geo;
using namespace tuning;
namespace {

struct Head {
    double error = 0;      // average distance / barb length
    double barb = 0;       // average length
};

// Are these points a head at tip? back points from the tip along the shaft.
std::optional<Head> headAt(QPointF tip, QPointF back, double shaft, const Points& path) {
    if (path.size() < 3) return {};
    const Points p = resampled(path, 48);
    if (p.isEmpty()) return {};
    QPointF left, right;
    double most = 0, least = 0;
    for (const auto& q : p) {
        const double side = cross(back, q - tip);
        if (side > most) { most = side; left = q; }
        if (side < least) { least = side; right = q; }
    }
    if (most <= 0 || least >= 0) return {};
    const QPointF l = left - tip, r = right - tip;
    const double ll = norm(l), lr = norm(r), al = angleBetween(back, l), ar = angleBetween(back, r);
    if (std::min(ll, lr) < HeadMinLength * shaft || std::max(ll, lr) > HeadMaxLength * shaft) return {};
    if (std::max(ll, lr) > HeadMaxLengthRatio * std::min(ll, lr)) return {};
    if (std::min(al, ar) < HeadMinAngle || std::max(al, ar) > HeadMaxAngle) return {};
    if (std::abs(al - ar) > HeadMaxAngleDifference) return {};
    Head h;
    h.barb = (ll + lr) / 2;
    if (length(path) > HeadMaxPath * h.barb) return {};
    double open = 0, filled = 0;
    for (const auto& q : p) {
        const double d = std::min(segmentDistance(q, tip, left), segmentDistance(q, tip, right));
        open += d;
        filled += std::min(d, segmentDistance(q, left, right));
    }
    h.error = open / double(p.size()) / h.barb;
    // Drawn as a triangle: the line between the barbs belongs to it.
    if (h.error > HeadMaxError) h.error = filled / double(p.size()) / h.barb;
    if (h.error > HeadMaxError) return {};
    return h;
}

}  // namespace

Fit arrow(const Points& p) {
    const double size = diagonal(p);
    const QVector<int> c = corners(p, CornerTolerance * size);
    const int n = int(c.size());
    if (n < 4 || n > ArrowMaxCorners) return {};
    QVector<double> along(p.size(), 0);
    for (int k = 1; k < n; ++k) along[c[k]] = along[c[k - 1]] + dist(p[c[k - 1]], p[c[k]]);   // without trembling

    // The shaft is the longest straight part.
    int from = -1, to = -1;
    double shaft = 0;
    for (int i = 0; i < n; ++i) for (int j = i + 1; j < n; ++j) {
        const QPointF a = p[c[i]], b = p[c[j]];
        const double l = dist(a, b);
        if (l <= shaft || along[c[j]] - along[c[i]] > ShaftMaxDetour * l) continue;
        bool straight = true;
        for (int k = i + 1; k < j; ++k) straight = straight && segmentDistance(p[c[k]], a, b) <= ShaftMaxDeviation * l;
        if (straight) { shaft = l; from = c[i]; to = c[j]; }
    }
    if (from < 0 || shaft < 0.5 * size) return {};
    const QPointF start = p[from], end = p[to], dir = unit(end - start);

    // Everything else belongs to the head at the nearer end, or runs back along the shaft.
    Points atStart, atEnd;
    double shaftError = 0;
    int shaftPoints = 0;
    const Points before = p.mid(0, from + 1), after = p.mid(to);
    for (const Points* part : {&before, &after}) {
        if (length(*part) < 1e-9) continue;
        const Points s = resampled(*part, std::max(8, int(length(*part) / (0.01 * size))));
        for (const auto& q : s) {
            const double x = dot(q - start, dir), y = std::abs(cross(q - start, dir));
            if (x > HeadMaxLength * shaft && x < (1 - HeadMaxLength) * shaft && y > 2 * ShaftMaxDeviation * shaft) return {};
            const bool nearShaft = y <= ShaftMaxDeviation * shaft && x > 0.12 * shaft && x < 0.88 * shaft;
            if (nearShaft && length(*part) > 1.2 * shaft) { shaftError += y; ++shaftPoints; continue; }
            (x < shaft / 2 ? atStart : atEnd) << q;
        }
    }
    const auto hs = headAt(start, dir, shaft, atStart), he = headAt(end, -dir, shaft, atEnd);
    if (!hs && !he) return {};
    // Something drawn at the other end that is not a head: this is not an arrow. Tiny hooks do not matter.
    if (!hs && length(atStart) > HookLength * shaft) return {};
    if (!he && length(atEnd) > HookLength * shaft) return {};

    const Points middle = resampled(p.mid(from, to - from + 1), Samples);
    for (const auto& q : middle) { shaftError += segmentDistance(q, start, end); ++shaftPoints; }
    Fit f;
    f.kind = hs && he ? Kind::DoubleArrow : Kind::Arrow;
    f.shape = ShapeKind::Line;
    f.score = shaftError / shaftPoints / size;
    for (const auto& h : {hs, he}) if (h) f.score += h->error * h->barb / size / 2;
    if (f.score > MaxError) return {};
    f.vertices = {start, end};
    f.headStart = hs.has_value();
    f.headEnd = he.has_value();
    if (f.headStart && !f.headEnd) {          // the head comes last in every arrow with one head
        std::swap(f.vertices[0], f.vertices[1]);
        std::swap(f.headStart, f.headEnd);
    }
    return f;
}

Fit headOnLine(const Points& p, const PreviousLine& line) {
    const double shaft = dist(line.from, line.to);
    if (shaft < MinSize || diagonal(p) > 1.3 * shaft) return {};
    Fit best;
    for (const bool atEnd : {true, false}) {
        const QPointF end = atEnd ? line.to : line.from, dir = unit(atEnd ? line.to - line.from : line.from - line.to);
        // The tip is the foremost point. The line's end may lie a little before or behind it.
        QPointF tip = p.first();
        for (const auto& q : p) if (dot(q - tip, dir) > 0) tip = q;
        const auto h = headAt(tip, -dir, shaft, p);
        if (!h || dist(tip, end) > SeparateHeadReach * h->barb || h->error >= best.score) continue;
        best.kind = Kind::Arrow;
        best.shape = ShapeKind::Line;
        best.score = h->error;
        best.vertices = {line.from, line.to};
        best.headStart = !atEnd;
        best.headEnd = atEnd;
        best.usesPreviousLine = true;
    }
    return best;
}

}  // namespace wb::fit
