// One block for every drawing call. "size" values are in board units, "px" is one device pixel in board units.
layout(std140, binding = 0) uniform Block {
    mat4 matrix;
    vec4 a;   // ink: px, opacity, mode (0 normal, 1 darken, 2 lighten), grain strength | others: see their shaders
    vec4 b;
    vec4 c;
    vec4 d;
};
