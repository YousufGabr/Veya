// Makes drawn polygons regular, the way OneNote does it.
#include "RecognizeTuning.h"
#include "ShapeFit.h"
#include <algorithm>

namespace wb::fit {
using namespace geo;
using namespace tuning;
namespace {

QPointF middle(const Points& v) {
    QPointF c;
    for (const auto& p : v) c += p;
    return c / double(v.size());
}
double direction(QPointF d) { return degrees(std::atan2(d.y(), d.x())); }

void turnAll(Points& v, double by) {
    const QPointF c = middle(v);
    for (auto& p : v) p = c + turned(p - c, by);
}
// Turns everything so that the direction d becomes horizontal or vertical, if it nearly is.
void snap(Points& v, QPointF d, double limit) {
    if (const double off = wrapped(direction(d), 90); std::abs(off) <= limit) turnAll(v, -off);
}

// Equal sides and angles around the same middle
void makeRegular(Points& v) {
    const int n = int(v.size());
    const QPointF c = middle(v);
    const double step = (signedArea(v) > 0 ? 360.0 : -360.0) / n;
    QPointF d;
    double r = 0;
    for (int i = 0; i < n; ++i) { d += turned(v[i] - c, -step * i); r += dist(v[i], c) / n; }
    for (int i = 0; i < n; ++i) v[i] = c + turned(unit(d) * r, step * i);
}
// The side nearest to horizontal or vertical decides.
void snapNearestSide(Points& v, double limit) {
    QPointF best;
    double least = INFINITY;
    for (qsizetype i = 0; i < v.size(); ++i) {
        const QPointF d = v[(i + 1) % v.size()] - v[i];
        if (const double off = std::abs(wrapped(direction(d), 90)); off < least - 1e-6) { least = off; best = d; }
    }
    snap(v, best, limit);
}

void triangle(Points& v) {
    double l[3];
    for (int i = 0; i < 3; ++i) l[i] = dist(v[(i + 1) % 3], v[(i + 2) % 3]);   // opposite corner i
    if (std::max({l[0], l[1], l[2]}) < EqualTriangleSides * std::min({l[0], l[1], l[2]})) {
        makeRegular(v);
        snapNearestSide(v, SnapTriangle);
        return;
    }
    for (int i = 0; i < 3; ++i) {
        const QPointF a = v[i], p = v[(i + 1) % 3], q = v[(i + 2) % 3];
        if (const double off = angleBetween(p - a, q - a) - 90; std::abs(off) <= RightTriangle) {
            // Both legs turn by half of the difference.
            const double by = cross(p - a, q - a) > 0 ? off / 2 : -off / 2;
            v[(i + 1) % 3] = a + turned(p - a, by);
            v[(i + 2) % 3] = a + turned(q - a, -by);
            snap(v, v[(i + 1) % 3] - a, SnapTriangle);
            return;
        }
    }
    for (int i = 0; i < 3; ++i) {
        const double a = l[(i + 1) % 3], b = l[(i + 2) % 3];
        if (std::max(a, b) >= EqualTwoSides * std::min(a, b)) continue;
        const QPointF p = v[(i + 1) % 3], q = v[(i + 2) % 3], m = (p + q) / 2, along = unit(q - p);
        const QPointF up(-along.y(), along.x());
        v[i] = m + up * dot(v[i] - m, up);     // the tip moves above the middle of the third side
        snap(v, q - p, SnapTriangle);
        return;
    }
}

// A diamond, as an upright shape plus an angle
bool diamond(Fit& f) {
    const Points& v = f.vertices;
    const QPointF d1 = v[2] - v[0], d2 = v[3] - v[1];
    double least = INFINITY, most = 0;
    for (int i = 0; i < 4; ++i) { const double l = dist(v[i], v[(i + 1) % 4]); least = std::min(least, l); most = std::max(most, l); }
    if (most > DiamondSides * least || std::abs(angleBetween(d1, d2) - 90) > DiamondCross) return false;
    // Angle of the diagonals, from both of them
    const double a1 = wrapped(direction(d1), 90), tilt = wrapped(a1 + wrapped(direction(d2) - a1, 90) / 2, 90);
    const bool upright = std::abs(tilt) <= DiamondUpright;
    double worst = 0;
    for (int i = 0; i < 4; ++i) worst = std::max(worst, std::abs(angleBetween(v[(i + 1) % 4] - v[i], v[(i + 2) % 4] - v[(i + 1) % 4]) - 90));
    if (!upright && (most > RhombusSides * least || worst <= RightAngle)) return false;
    const double turn = upright ? 0 : tilt;
    double rx = norm(d1) / 2, ry = norm(d2) / 2;
    const QPointF first = turned(d1, -turn);
    if (std::abs(first.x()) < std::abs(first.y())) std::swap(rx, ry);
    if (std::max(rx, ry) < EqualTriangleSides * std::min(rx, ry)) rx = ry = (rx + ry) / 2;
    f.origin = middle(v);
    f.rotation = turn;
    f.vertices = {{0, -ry}, {rx, 0}, {0, ry}, {-rx, 0}};
    f.kind = Kind::Diamond;
    return true;
}

// Rectangle or square, as an upright shape plus an angle
bool rectangle(Fit& f) {
    const Points& v = f.vertices;
    QPointF side[4];
    double l[4], off = 0;
    for (int i = 0; i < 4; ++i) { side[i] = v[(i + 1) % 4] - v[i]; l[i] = norm(side[i]); }
    for (int i = 0; i < 4; ++i) off += std::abs(angleBetween(side[i], side[(i + 1) % 4]) - 90) / 4;
    if (off > RightAngle || angleBetween(side[0], -side[2]) + angleBetween(side[1], -side[3]) > RectangleSkew) return false;
    // Direction of all sides together: four times the angle makes them point the same way.
    double cs = 0, sn = 0;
    for (int i = 0; i < 4; ++i) {
        const double a = 4 * std::atan2(side[i].y(), side[i].x());
        cs += l[i] * std::cos(a); sn += l[i] * std::sin(a);
    }
    double turn = degrees(std::atan2(sn, cs)) / 4, w = (l[0] + l[2]) / 2, h = (l[1] + l[3]) / 2;
    const double ratio = std::sqrt(std::abs(signedArea(v)) / (w * h));       // the area stays
    w *= ratio; h *= ratio;
    f.kind = std::max(w, h) < EqualSides * std::min(w, h) ? Kind::Square : Kind::Rectangle;
    if (std::abs(turn) <= SnapShape) turn = 0;
    else if (f.kind == Kind::Square && 45 - std::abs(turn) <= SnapShape) turn = 45;
    const QPointF first = turned(side[0], -turn);
    if (std::abs(first.x()) < std::abs(first.y())) std::swap(w, h);
    if (f.kind == Kind::Square) w = h = std::sqrt(w * h);
    f.origin = middle(v);
    f.rotation = turn;
    f.vertices = {{-w / 2, -h / 2}, {w / 2, -h / 2}, {w / 2, h / 2}, {-w / 2, h / 2}};
    return true;
}

// Parallelogram and trapezoid. Anything else stays as it was drawn.
void otherFour(Points& v) {
    QPointF side[4];
    for (int i = 0; i < 4; ++i) side[i] = v[(i + 1) % 4] - v[i];
    const double skew0 = angleBetween(side[0], -side[2]), skew1 = angleBetween(side[1], -side[3]);
    if (skew0 <= Parallel && skew1 <= Parallel) {
        const QPointF c = middle(v), a = (side[0] - side[2]) / 4, b = (side[1] - side[3]) / 4;
        v = {c - a - b, c + a - b, c + a + b, c - a + b};
        const double offA = std::abs(wrapped(direction(a), 90)), offB = std::abs(wrapped(direction(b), 90));
        snap(v, offA <= offB ? a : b, SnapShape);
        return;
    }
    if (std::min(skew0, skew1) > Parallel) return;
    if (skew1 < skew0) std::rotate(v.begin(), v.begin() + 1, v.end());
    // Now the sides from 0 to 1 and from 2 to 3 are the parallel ones. Both turn around their middles.
    const QPointF one = v[1] - v[0], two = v[2] - v[3], dir = unit(one + two);
    QPointF m1 = (v[0] + v[1]) / 2, m2 = (v[2] + v[3]) / 2;
    const double l1 = norm(one), l2 = norm(two);
    const QPointF up(-dir.y(), dir.x());
    const double left = degrees(std::atan2(dot(m2 - dir * l2 / 2 - m1 + dir * l1 / 2, dir), std::abs(dot(m2 - m1, up))));
    const double right = degrees(std::atan2(dot(m2 + dir * l2 / 2 - m1 - dir * l1 / 2, dir), std::abs(dot(m2 - m1, up))));
    if (std::abs(left + right) <= EqualLegs) {
        const double by = dot(m2 - m1, dir) / 2;
        m1 += dir * by;
        m2 -= dir * by;
    }
    v = {m1 - dir * l1 / 2, m1 + dir * l1 / 2, m2 + dir * l2 / 2, m2 - dir * l2 / 2};
    snap(v, dir, SnapShape);
}

}  // namespace

void tidyPolygon(Fit& f) {
    switch (f.vertices.size()) {
    case 3: triangle(f.vertices); break;
    case 4: if (!diamond(f) && !rectangle(f)) otherFour(f.vertices); break;
    default:                                    // always regular, with one side upright or flat
        makeRegular(f.vertices);
        snapNearestSide(f.vertices, 45);
        break;
    }
}

}  // namespace wb::fit
