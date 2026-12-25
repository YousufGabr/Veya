#version 440
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "line.glsl"
layout(location = 0) in vec2 position;
layout(location = 1) in vec4 pad;       // direction of the edge (2), half width, side
layout(location = 2) in vec4 color;
layout(location = 3) in vec4 extra;     // pressure, flags
layout(location = 0) out vec3 edge;
layout(location = 1) out vec4 ink;
void main() {
    vec2 move;
    widen(pad, extra.y, a.x, move, edge);
    ink = color;
    gl_Position = matrix * vec4(position + move, 0.0, 1.0);
}
