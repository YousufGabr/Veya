#version 440
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec2 corner;
layout(location = 0) out vec2 at;       // device pixels
void main() {
    at = corner * d.xy;
    gl_Position = matrix * vec4(corner * d.xy * a.x, 0.0, 1.0);
}
