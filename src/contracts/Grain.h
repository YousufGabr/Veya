// The pencil grain function of grain.glsl for the processor.
#pragma once
#include <QPointF>
#include <cmath>
#include <cstdint>

namespace wb {
namespace grain_detail {
using uint = std::uint32_t;
inline float floor(float v) { return std::floor(v); }
inline float mix(float a, float b, float t) { return a + (b - a) * t; }
inline float clamp(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
inline float smoothstep(float a, float b, float v) {
    const float t = clamp((v - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
struct Functions {  // member functions, so the shared text needs no "inline"
#include "grain.glsl"
};
}  // namespace grain_detail

inline float grain(QPointF local, float pressure) {
    grain_detail::Functions f;
    return f.wbGrain(float(local.x()), float(local.y()), pressure);
}
}  // namespace wb
