#version 440
// Shows a picture from the left to the right.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 color;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float amount;     // 0 to 1
};
layout(binding = 1) uniform sampler2D art;
void main() {
    color = texture(art, qt_TexCoord0) * smoothstep(0.0, 0.4, amount * 1.4 - qt_TexCoord0.x) * qt_Opacity;
}
