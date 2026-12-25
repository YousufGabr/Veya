#version 440
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(location = 0) in vec2 uv;
layout(location = 1) in vec4 edge;
layout(location = 0) out vec4 frag;
layout(binding = 1) uniform sampler2D picture;
float one(float d, float h) { d = abs(d); return clamp(min(d + 0.5, h) - max(d - 0.5, -h), 0.0, 1.0); }
void main() { frag = texture(picture, uv, -0.5) * (one(edge.x, edge.z) * one(edge.y, edge.w) * a.y); }
