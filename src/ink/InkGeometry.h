// Ribbons, exact outlines, hit test, erasing. No state, so it may be used from any thread.
#pragma once
#include "Ink.h"
#include "Rings.h"

namespace wb::ink {

class Geometry final : public IInkGeometry {
public:
    Ribbon ribbon(const StrokeData&, double tolerance) const override;
    QVector<QPolygonF> outline(const Object&, double tolerance) const override;
    QVector<QPolygonF> grainOutline(const Object&, qsizetype maxPoints) const override;
    bool hit(const Object&, QPointF world, double tolerance) const override;
    std::optional<QVector<ObjectPtr>> erase(const ObjectPtr&, const QVector<QPointF>& worldPath, double radius) const override;
};

// Pieces that together cover the object, all in the positive direction, so that "non-zero" filling gives
// exactly their union. Fragments: the rings, holes in the negative direction.
Paths64 parts(const Object&, double tolerance);
Paths64 parts(const Ribbon&, double tolerance);

int arcSteps(double radius, double angle, double tolerance);   // straight pieces for a part of a circle
double distance(QPointF p, QPointF a, QPointF b);              // to a straight piece
double distance(QPointF a, QPointF b, QPointF c, QPointF d);   // between two straight pieces
Object solid(Object);                                          // a dashed shape without its gaps
QPointF toLocal(const Object&, QPointF world);
bool inside(const QVector<QPolygonF>&, QPointF);               // odd-even

}  // namespace wb::ink
