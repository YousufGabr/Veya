#version 440
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "cover.glsl"
layout(location = 0) in vec3 edge;
layout(location = 1) in vec4 ink;
layout(location = 0) out vec4 frag;
void main() { frag = result(ink.rgb, cover(edge) * ink.a * a.y, a.z); }
