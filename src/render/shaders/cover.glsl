// How much of the pixel is covered by a line of half width h, at distance d from its middle. Thin lines fade.
float cover(vec3 edge) {
    float d = abs(edge.x);
    return clamp(min(d + 0.5, edge.y) - max(d - 0.5, -edge.y), 0.0, 1.0) * edge.z;
}
vec4 result(vec3 rgb, float amount, float mode) {
    if (mode > 1.5) {                                        // highlighter on a dark board: as highlighterOn() in Model.cpp
        float bright = dot(vec3(0.2126, 0.7152, 0.0722), rgb * rgb);
        return vec4(rgb * min(1.0, sqrt(0.15 / max(1e-6, bright))) * amount, amount);
    }
    if (mode > 0.5) return vec4(mix(vec3(1.0), rgb, amount), amount);
    return vec4(rgb, 1.0) * amount;
}
