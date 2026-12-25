// Pencil grain. This text is compiled both as GLSL and as C++ (Grain.h), so screen and export agree.
// Use only features that mean the same in both. Returns the coverage, 0 (paper) to 1 (full color).

float wbGrainHash(int x, int y) {
    uint h = uint(x) * 374761393u + uint(y) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h = h ^ (h >> 16);
    return float(h & 65535u) / 65535.0f;
}

float wbGrainNoise(float px, float py) {
    float fx = floor(px);
    float fy = floor(py);
    int x = int(fx);
    int y = int(fy);
    float tx = px - fx;
    float ty = py - fy;
    tx = tx * tx * (3.0f - 2.0f * tx);
    ty = ty * ty * (3.0f - 2.0f * ty);
    float a = mix(wbGrainHash(x, y), wbGrainHash(x + 1, y), tx);
    float b = mix(wbGrainHash(x, y + 1), wbGrainHash(x + 1, y + 1), tx);
    return mix(a, b, ty);
}

// local: position in the object's coordinates (plus grainOffset for strokes and fragments).
float wbGrain(float localX, float localY, float pressure) {
    float n = 0.65f * wbGrainNoise(localX * 1.1f, localY * 1.1f)
            + 0.35f * wbGrainNoise(localX * 2.7f + 17.0f, localY * 2.7f + 5.0f);
    float limit = mix(0.56f, 0.26f, clamp(pressure, 0.0f, 1.0f));
    return smoothstep(limit - 0.07f, limit + 0.07f, n);
}
