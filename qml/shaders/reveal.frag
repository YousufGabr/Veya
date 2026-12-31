#version 440
// Draws a picture on like the stroke of a brush. "map" tells for every point how far along the stroke it lies (red and
// green, 16 bits) and how far from the middle of the stroke (blue). FlowLine.cpp has the same point.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 color;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float head;       // where the point of the brush is
    float tip;        // length of the pointed end
    float shine;      // where a light runs along
    vec2 mapSize;
};
layout(binding = 1) uniform sampler2D art;
layout(binding = 2) uniform sampler2D map;

vec2 read(vec2 at) {
    vec3 c = texture(map, (at + 0.5) / mapSize).rgb;
    return vec2((c.r * 255.0 * 256.0 + c.g * 255.0) / 65535.0, c.b);
}
void main() {
    // Smoothed here, because the two halves of the number must not be mixed separately.
    vec2 p = qt_TexCoord0 * mapSize - 0.5, i = floor(p), f = p - i;
    vec2 m = mix(mix(read(i), read(i + vec2(1, 0)), f.x), mix(read(i + vec2(0, 1)), read(i + vec2(1, 1)), f.x), f.y);
    float t = clamp((head - m.x) / tip, 0.0, 1.0), width = t * (2.0 - t);
    float inside = width - m.y;                                         // the edge is one pixel wide, however large the logo is
    float seen = t <= 0.0 ? 0.0 : max(clamp(0.5 + inside / max(fwidth(inside), 1e-4), 0.0, 1.0), smoothstep(0.97, 1.0, width));
    vec4 c = texture(art, qt_TexCoord0);
    float light = 0.62 * exp(-pow((m.x - shine) / 0.06, 2.0));
    c.rgb = mix(c.rgb, vec3(c.a), light);
    color = c * seen * qt_Opacity;
}
