// Widens every edge by half a pixel. Returns the movement in board units.
// flags: 0 line, 1 outer edge of an area, 2 inner edge of an area, 3 end of a flat line.
void widen(vec4 pad, float flags, float px, out vec2 move, out vec3 edge) {
    float h = pad.z / px;
    float f = floor(flags * 255.0 + 0.5);
    float push = 0.5;
    float strength = 1.0;
    if (f == 1.0 || f == 3.0) strength = 0.0;
    if (f == 2.0) {
        push = min(0.5, h);
        strength = h >= 0.5 ? 1.0 : 2.0 * h / (h + 0.5);   // keeps the total amount of ink in thin areas
    }
    move = pad.xy * push * px;
    if (f == 1.0 || f == 2.0) edge = vec3(0.0, 1.0, strength);
    else edge = vec3(pad.w * (h + 0.5), h, strength);
}
