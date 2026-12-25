#version 440
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
// a: px, opacity. b: rectangle (x, y, width, height). c: the part of the picture (x, y, width, height)
layout(location = 0) in vec2 corner;    // 0 or 1
layout(location = 0) out vec2 uv;
layout(location = 1) out vec4 edge;     // distance from the middle and half size, in pixels
void main() {
    vec2 out1 = corner * 2.0 - 1.0;
    vec2 grow = out1 * 0.5 * a.x;
    vec2 p = b.xy + corner * b.zw + grow;
    uv = c.xy + (corner + grow / b.zw) * c.zw;
    edge = vec4(out1 * (b.zw * 0.5 / a.x + 0.5), b.zw * 0.5 / a.x);
    gl_Position = matrix * vec4(p, 0.0, 1.0);
}
