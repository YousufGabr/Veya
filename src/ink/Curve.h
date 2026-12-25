// Centripetal Catmull-Rom curves through points that carry a pressure.
#pragma once
#include "Model.h"
#include <vector>

namespace wb::ink {

struct Pt {
    double x = 0, y = 0, pressure = 0.5;
};
inline double dist(const Pt& a, const Pt& b) { return std::hypot(b.x - a.x, b.y - a.y); }

double widthFactor(Texture, double pressure);

struct Segment { Pt a, c1, c2, b; };   // the same piece as a Bezier curve
// The piece between b and c. a or d may be null at the ends of a line.
Segment segment(const Pt* a, const Pt& b, const Pt& c, const Pt* d);
int pieces(const Segment&, double tolerance);   // how many straight pieces stay within the tolerance
Pt at(const Segment&, double t);

// Only the points that are needed to rebuild the line, including its width, within the tolerance.
QVector<InkPoint> simplified(const QVector<InkPoint>&, Texture, double thickness, double tolerance, double maxGap);

}  // namespace wb::ink
