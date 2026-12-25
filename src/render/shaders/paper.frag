#version 440
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
// a: px, pattern (0 none, 1 dots, 2 grid, 3 lines), dot radius or line width in device pixels, distance in device pixels
// b: color of the paper. c: color of the pattern, premultiplied. d: size, position of one pattern point, in device pixels
layout(location = 0) in vec2 at;
layout(location = 0) out vec4 frag;
float line(float v, float start) {      // lines sit on whole pixels, so they stay sharp
    float n = floor((v - start) / a.w + 0.5);
    float left = floor(start + n * a.w - a.z * 0.5 + 0.5);
    return v >= left && v < left + a.z ? 1.0 : 0.0;
}
void main() {
    float m = 0.0;
    if (a.y > 2.5) m = line(at.y, d.w);
    else if (a.y > 1.5) m = max(line(at.x, d.z), line(at.y, d.w));
    else if (a.y > 0.5) {
        vec2 n = floor((at - d.zw) / a.w + 0.5);
        m = clamp(a.z + 0.5 - distance(at, d.zw + n * a.w), 0.0, 1.0);
    }
    frag = b * (1.0 - c.a * m) + c * m;
}
