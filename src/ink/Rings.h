// Exchange between Qt's polygons and Clipper2's whole-number paths.
#pragma once
#include "Model.h"
#include <clipper2/clipper.h>

namespace wb::ink {

using Clipper2Lib::Path64;
using Clipper2Lib::Paths64;
using Clipper2Lib::PolyTree64;

inline constexpr double Units = 4096;    // Clipper units per board unit

inline Clipper2Lib::Point64 toUnits(QPointF p) { return {std::llround(p.x() * Units), std::llround(p.y() * Units)}; }
inline Path64 toPath(const QPolygonF& r) {
    Path64 p;
    p.reserve(r.size());
    for (const auto& v : r) p.push_back(toUnits(v));
    return p;
}
inline QPolygonF toRing(const Path64& p) {
    QPolygonF r;
    r.reserve(qsizetype(p.size()));
    for (const auto& v : p) r << QPointF(v.x / Units, v.y / Units);
    return r;
}
inline double unitArea(const Path64& p) { return Clipper2Lib::Area(p) / (Units * Units); }   // outer rings: positive

}  // namespace wb::ink
