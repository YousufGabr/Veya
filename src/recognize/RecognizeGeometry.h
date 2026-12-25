// Small geometry helpers for lines drawn by hand.
#pragma once
#include <QPointF>
#include <QRectF>
#include <QVector>
#include <cmath>

namespace wb::geo {

using Points = QVector<QPointF>;

inline double dot(QPointF a, QPointF b) { return a.x() * b.x() + a.y() * b.y(); }
inline double cross(QPointF a, QPointF b) { return a.x() * b.y() - a.y() * b.x(); }
inline double norm(QPointF a) { return std::hypot(a.x(), a.y()); }
inline double dist(QPointF a, QPointF b) { return norm(a - b); }
inline QPointF unit(QPointF a) { const double l = norm(a); return l > 0 ? a / l : QPointF(1, 0); }
inline double degrees(double rad) { return rad * 57.29577951308232; }
inline double radians(double deg) { return deg / 57.29577951308232; }
QPointF turned(QPointF p, double deg);                 // clockwise on the screen
double angleBetween(QPointF a, QPointF b);             // 0 to 180 degrees
double wrapped(double deg, double period);             // into (-period/2, period/2]

double length(const Points&);
double diagonal(const Points&);
double signedArea(const Points&);                      // of the closed outline
double segmentDistance(QPointF p, QPointF a, QPointF b);
double outlineDistance(QPointF p, const Points& corners, bool closed);
Points resampled(const Points&, int n);                // evenly spaced, both ends included
QVector<int> corners(const Points&, double tolerance); // indices kept by line simplification, with both ends

struct Axis {                                          // straight line through centre
    QPointF centre, dir;
    double meanSquare = 0;                             // of the distances
};
Axis fitAxis(const QPointF* p, int n);

}  // namespace wb::geo
