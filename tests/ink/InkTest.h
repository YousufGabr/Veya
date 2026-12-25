// Helpers shared by the ink tests.
#pragma once
#include "BoardFactory.h"
#include "InkGeometry.h"
#include "InkTuning.h"
#include "StrokeBuilder.h"
#include "TestMain.h"
#include <QDir>
#include <QElapsedTimer>
#include <QPainter>
#include <QPainterPath>
#include <cmath>
#include <numeric>

namespace inktest {
using namespace wb;

inline double signedArea(const QPolygonF& r) {
    double s = 0;
    const QPointF o = r.isEmpty() ? QPointF() : r[0];
    for (qsizetype i = 0, n = r.size(), j = n - 1; i < n; j = i++) { const QPointF a = r[j] - o, b = r[i] - o; s += a.x() * b.y() - b.x() * a.y(); }
    return s / 2;
}
inline double area(const QVector<QPolygonF>& v) { double a = 0; for (const auto& r : v) a += signedArea(r); return std::abs(a); }
inline double area(const QVector<ObjectPtr>& v) { double a = 0; for (const auto& o : v) a += area(o->as<FragmentData>()->rings); return a; }

struct Rng {
    QRandomGenerator g;
    explicit Rng(quint32 seed) : g(seed) {}
    double u(double lo, double hi) { return lo + g.generateDouble() * (hi - lo); }
    double normal() { return std::sqrt(-2 * std::log(1 - g.generateDouble())) * std::cos(2 * M_PI * g.generateDouble()); }
};

inline PenProfile pen(Texture t, float thickness, QRgb c = 0xff000000) { return {newId(), {}, t, thickness, c}; }

// Cursive loops, about as fast as normal writing (in px/s at 100 %).
inline QPointF cursive(double t) {
    return {t * 140 + 11 * std::sin(2 * M_PI * 3.1 * t), 16 * std::cos(2 * M_PI * 3.1 * t) * (1 + 0.35 * std::sin(t * 5))};
}
inline ObjectPtr written(Texture t, float thickness, double seconds, quint32 seed = 1, double pressure = -1, QRgb c = 0xff000000) {
    ink::StrokeBuilder b;
    Rng r(seed);
    b.begin(pen(t, thickness, c), 1);
    const double phase = r.u(0, 10);
    for (int i = 0; i * 0.005 <= seconds; ++i) {
        const double s = i * 0.005;
        const double p = pressure >= 0 ? pressure : std::clamp(0.5 + 0.35 * std::sin(s * 9 + phase), 0.02, 1.0);
        b.add({cursive(s + phase) - cursive(phase), p, true, i * 5000});
    }
    return b.finish();
}

// "" if every ring is a sensible polygon: finite, not empty, no edges crossing by more than the rounding.
inline QString problem(const QVector<QPolygonF>& rings) {
    struct Edge { QPointF a, b; double x0, x1; };
    std::vector<Edge> e;
    if (rings.isEmpty()) return QStringLiteral("no rings");
    for (const auto& r : rings) {
        if (r.size() < 3) return QStringLiteral("ring with %1 points").arg(r.size());
        if (signedArea(r) == 0) return QStringLiteral("ring without area");
        for (qsizetype i = 0, n = r.size(), j = n - 1; i < n; j = i++) {
            if (!std::isfinite(r[i].x()) || !std::isfinite(r[i].y())) return QStringLiteral("not finite");
            e.push_back({r[j], r[i], std::min(r[j].x(), r[i].x()), std::max(r[j].x(), r[i].x())});
        }
    }
    std::sort(e.begin(), e.end(), [](const Edge& a, const Edge& b) { return a.x0 < b.x0; });
    const auto away = [](QPointF p, QPointF a, QPointF b) { const QPointF d = b - a; const double l = std::hypot(d.x(), d.y());
        return l > 0 ? (d.x() * (p.y() - a.y()) - d.y() * (p.x() - a.x())) / l : 0.0; };
    const double tiny = 3 / ink::Units;
    for (size_t i = 0; i < e.size(); ++i) for (size_t k = i + 1; k < e.size() && e[k].x0 < e[i].x1; ++k) {
        const Edge &p = e[i], &q = e[k];
        if (std::max(p.a.y(), p.b.y()) < std::min(q.a.y(), q.b.y()) || std::max(q.a.y(), q.b.y()) < std::min(p.a.y(), p.b.y())) continue;
        const double a = away(q.a, p.a, p.b), b = away(q.b, p.a, p.b), c = away(p.a, q.a, q.b), d = away(p.b, q.a, q.b);
        if (a * b < 0 && c * d < 0 && std::min({std::abs(a), std::abs(b), std::abs(c), std::abs(d)}) > tiny)
            return QStringLiteral("edges cross at %1, %2").arg(p.a.x()).arg(p.a.y());
    }
    return {};
}

inline QPainterPath painterPath(const QVector<QPolygonF>& rings) {
    QPainterPath p;
    p.setFillRule(Qt::OddEvenFill);
    for (const auto& r : rings) { p.addPolygon(r); p.closeSubpath(); }
    return p;
}
inline void paint(QPainter& p, const IInkGeometry& g, const Object& o) {
    const bool pencil = (o.as<StrokeData>() && o.as<StrokeData>()->texture == Texture::Pencil) || (o.as<FragmentData>() && o.as<FragmentData>()->texture == Texture::Pencil);
    const QRgb c = o.as<StrokeData>() ? o.as<StrokeData>()->color : o.as<ShapeData>() ? o.as<ShapeData>()->color : o.as<FragmentData>()->color;
    const bool marker = o.as<StrokeData>() && o.as<StrokeData>()->texture == Texture::Highlighter;
    p.save();
    p.setTransform(worldTransform(o), true);
    if (marker) p.setCompositionMode(QPainter::CompositionMode_Darken);
    p.fillPath(painterPath(pencil ? g.grainOutline(o, 1'000'000) : g.outline(o, 0.05)), QColor(c));
    p.restore();
}
}  // namespace inktest
