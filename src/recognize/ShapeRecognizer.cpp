#include "ShapeRecognizer.h"
#include "RecognizeTuning.h"
#include "ShapeFit.h"
#include <algorithm>

namespace wb {
using namespace geo;
using namespace tuning;
namespace {

QRectF boundsOf(const ShapeData& s) {
    if (s.kind == ShapeKind::Ellipse) {
        const QPointF r = s.vertices.first();
        return {-r.x(), -r.y(), 2 * r.x(), 2 * r.y()};
    }
    QPointF a = s.vertices.first(), b = a;
    for (const auto& p : s.vertices) {
        a = {std::min(a.x(), p.x()), std::min(a.y(), p.y())};
        b = {std::max(b.x(), p.x()), std::max(b.y(), p.y())};
    }
    return {a, b};
}

// The origin has to be the middle of the bounds.
void centre(RecognizedShape& r) {
    if (r.shape.kind == ShapeKind::Ellipse) return;
    const QPointF c = boundsOf(r.shape).center();
    for (auto& p : r.shape.vertices) p -= c;
    r.origin += turned(c, r.rotation);
}

}  // namespace

std::optional<RecognizedShape> ShapeRecognizer::recognize(const QVector<QPointF>& world, const PenProfile& pen,
                                                          qint64 endUs, const std::optional<PreviousLine>& previous) const {
    fit::Fit f = fit::best(world, endUs, previous);
    if (f.kind == fit::Kind::None) return {};
    RecognizedShape r;
    r.shape.kind = f.shape;
    r.shape.vertices = f.vertices;
    r.shape.headStart = f.headStart;
    r.shape.headEnd = f.headEnd;
    r.shape.texture = pen.texture;
    r.shape.color = pen.color;
    r.shape.thickness = pen.thickness;
    r.origin = f.origin;
    r.rotation = f.rotation < 0 ? f.rotation + 360 : f.rotation;
    r.usesPreviousLine = f.usesPreviousLine;
    centre(r);
    return r;
}

// As in OneNote: the end of a line follows the pen; everything else turns and grows around its middle, so that
// the place where the pen was held stays under it.
RecognizedShape ShapeRecognizer::adjust(const RecognizedShape& start, QPointF holdPos, QPointF pen,
                                        bool steps) const {
    if (start.shape.vertices.isEmpty() || !std::isfinite(pen.x()) || !std::isfinite(pen.y())) return start;
    const QRectF box = boundsOf(start.shape);
    const double size = std::hypot(box.width(), box.height());
    if (size <= 0 || (holdPos == pen && !steps)) return start;     // the drawing tool leaves out trembling, because it knows the zoom
    RecognizedShape r = start;
    const auto snapped = [&](double angle, double period, double limit) {
        if (steps) return std::round(angle / 45) * 45;
        const double off = wrapped(angle, period);
        return std::abs(off) <= limit ? angle - off : angle;
    };

    if (start.shape.kind == ShapeKind::Line) {
        if (start.shape.vertices.size() < 2) return start;
        const auto world = [&](int i) { return start.origin + turned(start.shape.vertices[i], start.rotation); };
        // An arrow is held at its head, which may have been drawn some way past the tip.
        const int moving = start.shape.headStart != start.shape.headEnd ? int(start.shape.headEnd)
                                                                        : int(dist(holdPos, world(1)) <= dist(holdPos, world(0)));
        const QPointF fixed = world(1 - moving), d = pen - fixed;
        if (norm(d) < MinObjectSize) return start;
        const double angle = degrees(std::atan2(d.y(), d.x())), to = snapped(angle, 90, SnapLine);
        const QPointF end = to == angle ? pen : fixed + turned({norm(d), 0}, to);
        r.origin = (fixed + end) / 2;
        r.rotation = 0;
        r.shape.vertices[moving] = end - r.origin;
        r.shape.vertices[1 - moving] = fixed - r.origin;
        return r;
    }

    const QPointF from = holdPos - start.origin, to = pen - start.origin;
    const double least = MinObjectSize / std::max(MinObjectSize, std::min(size, std::max(box.width(), box.height())));
    const double scale = std::max(least, norm(to) / std::max(norm(from), HoldLeastReach * size));
    double turn = 0;
    if (norm(from) >= HoldLeastReach * size && norm(to) > 0)
        turn = degrees(std::atan2(cross(from, to), dot(from, to)));
    const double angle = std::fmod(snapped(start.rotation + turn, 90, SnapTurn) + 720, 360.0);
    r.rotation = angle;
    for (auto& p : r.shape.vertices) p *= scale;
    return r;
}

}  // namespace wb
