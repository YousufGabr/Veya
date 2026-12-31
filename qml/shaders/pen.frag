#version 440
// The head of the pen, drawn on by the same point as the stroke before it (reveal.frag), which ends as the point of the
// pen. Lengths are in the units of the logo, 1272 x 1108.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 color;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float head;       // where the point is, as a part of the stroke; the pen begins at 1
    float tip;        // length of the pointed end
    float stroke;     // length of the stroke
};
layout(binding = 1) uniform sampler2D art;
void main() {
    vec2 p = qt_TexCoord0 * vec2(1272.0, 1108.0) - vec2(886.5, 268.5);    // from the middle of the cut end of the stroke
    float along = dot(p, vec2(-0.585, 0.811)), across = dot(p, vec2(0.811, 0.585)) + 0.0537 * along;
    float out_ = clamp((head - 1.0) * stroke / 400.0, 0.0, 1.0);
    float t = clamp((head - 1.0 + (5.0 * out_ - along) / stroke) / tip, 0.0, 1.0);
    float broad = 74.0 * (1.0 + 0.5 * smoothstep(0.25, 0.75, out_));      // the pen gets broader than the stroke
    float inside = t * (2.0 - t) * broad - abs(across);
    float seen = out_ >= 1.0 ? 1.0 : t <= 0.0 ? 0.0 : clamp(0.5 + inside / max(fwidth(inside), 1e-4), 0.0, 1.0);
    color = texture(art, qt_TexCoord0) * seen * qt_Opacity;
}
