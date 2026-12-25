// Generates drawings as a hand would make them: shaky, rounded, overshooting, at uneven speed. Reproducible by seed.
#pragma once
#include "Model.h"
#include "Recognize.h"
#include <QRandomGenerator>

namespace wbtest {

// "Tuning" seeds may be used while changing RecognizeTuning.h; the tests measure with "Measuring" seeds.
inline constexpr quint32 TuningSeed = 1000, MeasuringSeed = 770001;

enum class Truth { Line, Arrow, ArrowSeparateHead, DoubleArrow, Circle, Ellipse, Triangle, Square, Rectangle, Diamond,
                   Quad, Pentagon, Hexagon, Count };
const char* name(Truth);

struct Drawing {
    QVector<QPointF> points;
    Truth truth = Truth::Line;
    QVector<QPointF> ideal;                       // what was meant: corners, both ends, or many points of an ellipse
    std::optional<wb::PreviousLine> previous;
    double size = 0;
};
Drawing drawShape(Truth, QRandomGenerator&);

enum class Negative { LatinLetter, LatinWord, ArabicLetter, ArabicWord, Underline, RepeatedUnderline, Hatching,
                      Shading, CrossShading, Count };
const char* name(Negative);
struct NegativeDrawing {
    QVector<QPointF> points;
    QString what;
    QVector<QPointF> below;                       // an older line this was drawn over
};
NegativeDrawing drawNegative(Negative, QRandomGenerator&);
NegativeDrawing drawShapeLikeLetter(QRandomGenerator&);   // o, 0, l, 1, alef, dash: cannot be told from shapes

QVector<QPointF> drawScribble(const QRectF& over, double angle, QRandomGenerator&);

// The line a hand makes when it follows the path. shake is relative to size.
QVector<QPointF> byHand(const QVector<QPointF>& path, double size, double shake, double rounding, QRandomGenerator&,
                        bool holdAtEnd = true);
wb::Object strokeObject(const QVector<QPointF>& world, wb::Texture = wb::Texture::Pen);
double uniform(QRandomGenerator&, double from, double to);

}  // namespace wbtest
