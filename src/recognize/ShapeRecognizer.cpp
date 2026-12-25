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
    if (f.shape == ShapeKind::Line && !f.usesPreviousLine) {
        // Turn around the middle, so that neither end moves far.
        const QPointF m = (f.vertices[0] + f.vertices[1]) / 2;
        f.vertices[1] = fit::snappedEnd(m, f.vertices[1]);
        f.vertices[0] = 2 * m - f.vertices[1];
    }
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

RecognizedShape ShapeRecognizer::adjust(const RecognizedShape& start, QPointF holdPos, QPointF pen,
                                        bool keepProportions) const {
    if (start.shape.vertices.isEmpty() || !std::isfinite(pen.x()) || !std::isfinite(pen.y())) return start;
    const QRectF box = boundsOf(start.shape);
    const double size = std::hypot(box.width(), box.height());
    if (size <= 0 || holdPos == pen) return start;     // the drawing tool leaves out trembling, because it knows the zoom
    RecognizedShape r = start;
    const QPointF hold = turned(holdPos - start.origin, -start.rotation);
    const QPointF by = turned(pen - holdPos, -start.rotation);

    if (start.shape.kind == ShapeKind::Line) {
        if (start.shape.vertices.size() < 2) return start;
        const int moving = dist(hold, start.shape.vertices[1]) <= dist(hold, start.shape.vertices[0]) ? 1 : 0;
        const QPointF fixed = start.shape.vertices[1 - moving], was = start.shape.vertices[moving];
        const QPointF dir = unit(was - fixed);
        QPointF end = was + by;
        if (keepProportions) end = fixed + dir * dot(end - fixed, dir);       // only the length changes
        if (dot(end - fixed, end - fixed) < MinObjectSize * MinObjectSize) return start;
        // Snapping is meant for the board's axes, so it uses the direction on the board.
        end = turned(fit::snappedEnd(turned(fixed, r.rotation), turned(end, r.rotation)), -r.rotation);
        r.shape.vertices[moving] = end;
        centre(r);
        return r;
    }

    const double sideX = hold.x() < box.center().x() ? -1 : 1, sideY = hold.y() < box.center().y() ? -1 : 1;
    const QPointF fixed(sideX < 0 ? box.right() : box.left(), sideY < 0 ? box.bottom() : box.top());
    const double w = box.width(), h = box.height();
    double sx = w > 0 ? (w + sideX * by.x()) / w : 1, sy = h > 0 ? (h + sideY * by.y()) / h : 1;
    const double minX = w > 0 ? std::min(1.0, MinObjectSize / w) : 1, minY = h > 0 ? std::min(1.0, MinObjectSize / h) : 1;
    if (keepProportions) {
        sx = sy = std::max({(sx * w * w + sy * h * h) / (w * w + h * h), minX, minY});
    } else {
        sx = std::max(sx, minX);
        sy = std::max(sy, minY);
    }
    if (r.shape.kind == ShapeKind::Ellipse) {
        const QPointF centreNow(fixed.x() * (1 - sx), fixed.y() * (1 - sy));
        r.shape.vertices[0] = {start.shape.vertices[0].x() * sx, start.shape.vertices[0].y() * sy};
        r.origin += turned(centreNow, r.rotation);
        return r;
    }
    for (auto& p : r.shape.vertices) p = {fixed.x() + (p.x() - fixed.x()) * sx, fixed.y() + (p.y() - fixed.y()) * sy};
    centre(r);
    return r;
}

}  // namespace wb
