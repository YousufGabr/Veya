// Fits clean shapes to a line drawn by hand. Used by ShapeRecognizer.
#pragma once
#include "RecognizeGeometry.h"
#include "Recognize.h"

namespace wb::fit {

enum class Kind { None, Line, Arrow, DoubleArrow, Circle, Ellipse, Triangle, Square, Rectangle, Diamond, Quad,
                  Pentagon, Hexagon };

struct Fit {
    Kind kind = Kind::None;
    double score = INFINITY;       // average distance / size, plus the penalty
    ShapeKind shape = ShapeKind::Polygon;
    geo::Points vertices;          // relative to origin before rotation; not yet centred
    QPointF origin;
    double rotation = 0;
    bool headStart = false, headEnd = false, usesPreviousLine = false;
};

geo::Points prepared(const geo::Points& raw);        // without repeated points and trembling at the end
Fit line(const geo::Points& prepared);
Fit arrow(const geo::Points& prepared);
Fit headOnLine(const geo::Points& prepared, const PreviousLine&);
Fit closedShape(const geo::Points& prepared);        // None if it is open or unclear
Fit best(const geo::Points& raw, qint64 endUs, const std::optional<PreviousLine>&);

// Turns the end around the fixed one if the line is nearly horizontal or vertical.
QPointF snappedEnd(QPointF fixed, QPointF end);

}  // namespace wb::fit
