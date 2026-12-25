#version 440
layout(location = 0) in vec4 position;
layout(location = 1) in vec2 coord;
layout(location = 0) out vec2 local;
layout(std140, binding = 0) uniform buf { mat4 matrix; vec4 color; float mode; float pressure; };
void main() { local = coord; gl_Position = matrix * position; }
