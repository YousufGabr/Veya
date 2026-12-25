#version 440
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "cover.glsl"
#include "../../contracts/grain.glsl"
layout(location = 0) in vec3 edge;
layout(location = 1) in vec4 ink;
layout(location = 2) in vec3 local;
layout(location = 0) out vec4 frag;
void main() {
    // Far away the grain is finer than a pixel and would flicker, so it turns into its average.
    float average = 0.3595 + 0.767 * local.z - 0.196 * local.z * local.z;
    float g = a.w > 0.0 ? mix(average, wbGrain(local.x, local.y, local.z), a.w) : average;
    frag = result(ink.rgb, cover(edge) * ink.a * g * a.y, a.z);
}
