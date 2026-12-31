#version 440
// The quiet backdrop: folds of silk in the colors of the logo. It moves only while "phase" changes.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 color;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float phase;
    float strength;
    float aspect;
    vec4 page;
    vec4 first;
    vec4 second;
    vec4 third;
};
float fold(vec2 p, float base, float amp, float freq, float shift, float depth) {
    float y = base + amp * sin(p.x * freq + shift) + amp * 0.45 * sin(p.x * freq * 1.9 - shift * 1.3);
    float d = p.y - y;
    return smoothstep(-0.0015, 0.0015, d) * exp(-max(d, 0.0) / depth);
}
void main() {
    vec2 p = vec2(qt_TexCoord0.x * aspect, qt_TexCoord0.y);
    vec3 c = page.rgb;
    float glow = exp(-dot((p - vec2(aspect * 0.92, -0.08)) * vec2(0.9, 1.25), (p - vec2(aspect * 0.92, -0.08)) * vec2(0.9, 1.25)) * 2.2);
    c = mix(c, second.rgb, glow * 0.55 * strength);
    c = mix(c, third.rgb, fold(p, 0.66, 0.075, 1.55, phase * 0.9 + 0.4, 0.34) * 0.62 * strength);
    c = mix(c, second.rgb, fold(p, 0.77, 0.060, 1.95, -phase * 0.7 + 2.1, 0.26) * 0.50 * strength);
    c = mix(c, first.rgb, fold(p, 0.89, 0.045, 2.30, phase * 1.1 + 4.0, 0.20) * 0.42 * strength);
    // A little noise, so that the slow gradients show no steps.
    float n = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453) - 0.5;
    color = vec4(c + n / 255.0, 1.0) * qt_Opacity;
}
