#version 440
// Draws a picture on like ink. "map" tells for every point how far along the stroke it lies (red and green, 16 bits)
// and how far from the middle of the stroke (blue).
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 color;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float head;       // where the point of the pen is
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
    vec2 a = read(i), b = read(i + vec2(1, 0)), c = read(i + vec2(0, 1)), d = read(i + vec2(1, 1));
    vec2 m = max(max(abs(a - b), abs(c - d)), abs(a - c)).x > 0.02 ? (f.x + f.y < 1.0 ? a : d) : mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
    float width = pow(clamp((head - m.x) / tip, 0.0, 1.0), 0.75);
    const float soft = 0.05;
    float seen = head <= m.x ? 0.0 : smoothstep(0.0, 2.0 * soft, width * (1.0 + 2.0 * soft) - m.y);
    vec4 t = texture(art, qt_TexCoord0);
    float light = 0.62 * exp(-pow((m.x - shine) / 0.055, 2.0));
    t.rgb = mix(t.rgb, vec3(t.a), light);
    color = t * seen * qt_Opacity;
}
