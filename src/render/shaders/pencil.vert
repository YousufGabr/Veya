#version 440
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "line.glsl"
layout(location = 0) in vec2 position;
layout(location = 1) in vec4 pad;
layout(location = 2) in vec4 color;
layout(location = 3) in vec4 extra;
layout(location = 4) in vec2 grainAt;   // the same place in the object's own coordinates
layout(location = 5) in vec2 turn;      // cosine and sine of the object's rotation
layout(location = 0) out vec3 edge;
layout(location = 1) out vec4 ink;
layout(location = 2) out vec3 local;    // place and pressure
void main() {
    vec2 move;
    widen(pad, extra.y, a.x, move, edge);
    ink = color;
    local = vec3(grainAt + vec2(move.x * turn.x + move.y * turn.y, move.y * turn.x - move.x * turn.y), extra.x);
    gl_Position = matrix * vec4(position + move, 0.0, 1.0);
}
