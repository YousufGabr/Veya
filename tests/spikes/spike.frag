#version 440
#extension GL_GOOGLE_include_directive : require
#include "../../src/contracts/grain.glsl"
layout(location = 0) in vec2 local;
layout(location = 0) out vec4 frag;
layout(std140, binding = 0) uniform buf { mat4 matrix; vec4 color; float mode; float pressure; };
void main() {
    if (mode > 0.5) { float g = wbGrain(local.x, local.y, pressure); frag = vec4(g, g, g, 1.0); }
    else frag = vec4(color.rgb, 1.0);
}
