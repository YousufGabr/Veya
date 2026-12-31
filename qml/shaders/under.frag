#version 440
// A letter that comes out from under the logo: only what lies to the right of the logo's right arm is seen. The edge runs
// along the middle of the arm, which is drawn over it. Lengths are in the units of the logo, 1272 x 1108.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 color;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 at;          // where this picture lies, from the corner of the logo
    vec2 size;
};
layout(binding = 1) uniform sampler2D art;
void main() {
    vec2 p = at + qt_TexCoord0 * size;
    float y = (clamp(p.y, 190.0, 1040.0) - 600.0) / 400.0;
    float arm = 1072.9 + y * (-178.3 + y * (5.2 + y * (-37.4 - y * 86.6)));
    arm += 160.0 * smoothstep(1000.0, 1070.0, p.y);       // the letter y reaches a little lower than the logo
    color = texture(art, qt_TexCoord0) * smoothstep(-3.0, 3.0, p.x - arm) * qt_Opacity;
}
