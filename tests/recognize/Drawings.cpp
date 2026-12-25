#include "Drawings.h"
#include "RecognizeGeometry.h"
#include <algorithm>
#include <cmath>

using namespace wb;
using namespace wb::geo;
namespace wbtest {
namespace {

using R = QRandomGenerator;
bool chance(R& r, double p) { return r.generateDouble() < p; }
double gauss(R& r) {
    return std::sqrt(-2 * std::log(1 - r.generateDouble())) * std::cos(6.2831853 * r.generateDouble());
}

Points place(Points p, double scale, double angle, QPointF at) {
    for (auto& q : p) q = at + turned(q * scale, angle);
    return p;
}

Points spline(const Points& c, int per = 14) {     // smooth curve through the points
    Points out;
    const auto n = c.size();
    for (qsizetype i = 0; i + 1 < n; ++i) {
        const QPointF a = c[std::max<qsizetype>(0, i - 1)], b = c[i], d = c[i + 1], e = c[std::min(n - 1, i + 2)];
        for (int k = 0; k < per; ++k) {
            const double t = double(k) / per, t2 = t * t, t3 = t2 * t;
            out << 0.5 * (2 * b + (d - a) * t + (2 * a - 5 * b + 4 * d - e) * t2 + (3 * b - a - 3 * d + e) * t3);
        }
    }
    out << c.last();
    return out;
}

struct Glyph { const char* name; Points p; double advance; };

// Letters in one stroke. Baseline 0, small letters 1 high, y downwards.
const QVector<Glyph>& latin() {
    static const QVector<Glyph> g{
        {"a", {{.8, -.85}, {.4, -1}, {.05, -.5}, {.35, 0}, {.75, -.4}, {.8, -.95}, {.8, -.3}, {1.05, 0}}, 1.15},
        {"b", {{.1, -.4}, {.45, -1.6}, {.3, -2.1}, {.15, -1.3}, {.15, -.2}, {.45, 0}, {.8, -.4}, {.5, -.95}, {.2, -.6}}, 1.0},
        {"c", {{.8, -.8}, {.45, -1}, {.05, -.5}, {.4, 0}, {.9, -.25}}, 1.0},
        {"d", {{.75, -.8}, {.4, -1}, {.05, -.5}, {.35, 0}, {.75, -.5}, {.85, -2}, {.8, -.4}, {1.05, 0}}, 1.15},
        {"e", {{.05, -.45}, {.6, -.55}, {.75, -.85}, {.4, -1}, {.05, -.5}, {.4, 0}, {.9, -.2}}, 1.0},
        {"f", {{.05, -.4}, {.5, -1.5}, {.45, -2.05}, {.25, -1.4}, {.2, .7}, {.4, .9}, {.45, .2}, {.3, -.1}, {.8, -.3}}, .9},
        {"g", {{.75, -.85}, {.4, -1}, {.05, -.5}, {.4, -.05}, {.75, -.5}, {.8, -.9}, {.75, .6}, {.4, 1}, {.1, .7}, {.9, -.1}}, 1.05},
        {"h", {{.1, -.4}, {.4, -1.7}, {.25, -2.1}, {.1, -1}, {.1, 0}, {.15, -.6}, {.5, -1}, {.7, -.6}, {.7, -.1}, {.95, 0}}, 1.05},
        {"j", {{.4, -1}, {.4, .5}, {.2, 1}, {-.1, .7}, {.6, -.1}}, .7},
        {"k", {{.1, -.4}, {.4, -1.8}, {.15, -1.9}, {.1, 0}, {.2, -.6}, {.6, -1}, {.6, -.7}, {.2, -.5}, {.6, -.1}, {.9, 0}}, 1.0},
        {"m", {{0, -.9}, {.1, -1}, {.12, 0}, {.2, -.7}, {.45, -1}, {.55, -.6}, {.55, 0}, {.65, -.7}, {.9, -1}, {1, -.6}, {1, -.1}, {1.25, 0}}, 1.35},
        {"n", {{0, -.9}, {.1, -1}, {.12, 0}, {.2, -.7}, {.5, -1}, {.65, -.6}, {.65, -.1}, {.9, 0}}, 1.0},
        {"p", {{.05, -.8}, {.15, -1}, {.15, 1}, {.15, -.4}, {.5, -1}, {.85, -.5}, {.5, 0}, {.2, -.2}}, 1.0},
        {"q", {{.75, -.85}, {.4, -1}, {.05, -.5}, {.4, -.05}, {.75, -.6}, {.75, .9}, {1, .6}}, 1.05},
        {"r", {{0, -.8}, {.12, -1}, {.12, 0}, {.2, -.6}, {.45, -1}, {.7, -.9}}, .8},
        {"s", {{.75, -.85}, {.4, -1}, {.1, -.75}, {.4, -.5}, {.7, -.25}, {.4, 0}, {.05, -.15}}, .9},
        {"u", {{0, -1}, {.05, -.3}, {.3, 0}, {.6, -.3}, {.65, -1}, {.65, -.2}, {.9, 0}}, 1.0},
        {"v", {{0, -1}, {.35, 0}, {.7, -1}}, .9},
        {"w", {{0, -1}, {.25, 0}, {.5, -.8}, {.75, 0}, {1, -1}}, 1.2},
        {"y", {{0, -1}, {.1, -.3}, {.4, -.1}, {.65, -1}, {.6, .5}, {.3, 1}, {.05, .7}, {.8, -.1}}, .95},
        {"z", {{.05, -1}, {.7, -1}, {.05, 0}, {.8, 0}}, .9},
        {"2", {{.05, -1.6}, {.4, -2}, {.75, -1.6}, {.4, -.8}, {0, 0}, {.8, 0}}, 1},
        {"3", {{.05, -1.8}, {.5, -2}, {.7, -1.5}, {.3, -1.1}, {.8, -.6}, {.4, 0}, {0, -.2}}, 1},
        {"5", {{.75, -2}, {.15, -2}, {.1, -1.1}, {.5, -1.2}, {.8, -.6}, {.4, 0}, {0, -.2}}, 1},
        {"6", {{.7, -1.9}, {.2, -1.2}, {.05, -.5}, {.4, 0}, {.75, -.5}, {.4, -.9}, {.1, -.5}}, 1},
        {"8", {{.7, -1.7}, {.4, -2}, {.1, -1.6}, {.4, -1.1}, {.75, -.5}, {.4, 0}, {.05, -.5}, {.4, -1}, {.7, -1.6}}, 1},
        {"9", {{.7, -1.6}, {.4, -2}, {.05, -1.5}, {.4, -1.1}, {.7, -1.7}, {.65, -.6}, {.4, 0}}, 1}};
    return g;
}
// Arabic shapes, written from right to left (advance is negative).
const QVector<Glyph>& arabic() {
    static const QVector<Glyph> g{
        {"beh", {{0, -.6}, {-.1, -.1}, {-.9, .05}, {-1.8, -.05}, {-1.95, -.6}}, -2.1},
        {"beh-medial", {{0, 0}, {-.3, -.05}, {-.4, -.6}, {-.45, -.05}, {-.8, 0}}, -.8},
        {"seen", {{0, 0}, {-.05, -.5}, {-.15, 0}, {-.4, -.05}, {-.45, -.5}, {-.55, 0}, {-.8, -.05}, {-.9, -.5}, {-1, .3}, {-1.5, .8}, {-2.1, .4}, {-2.1, -.1}}, -2.3},
        {"seen-medial", {{0, 0}, {-.2, -.45}, {-.3, 0}, {-.5, -.4}, {-.6, 0}, {-.8, -.45}, {-.95, 0}, {-1.3, 0}}, -1.3},
        {"hah", {{0, -.7}, {-.5, -.9}, {-1, -.6}, {-.4, -.6}, {.0, -.5}, {-.8, -.1}, {-1, .7}, {-.4, 1.2}, {.2, 1}}, -1.3},
        {"hah-medial", {{0, 0}, {-.5, -.3}, {-1, -.7}, {-1.1, -.5}, {-.6, -.1}, {-1.4, 0}}, -1.4},
        {"dal", {{-.1, -.8}, {.05, -.4}, {-.05, 0}, {-.5, 0}}, -.7},
        {"reh", {{0, -.4}, {.0, 0}, {-.3, .5}, {-.8, .7}}, -.8},
        {"sad", {{0, 0}, {-.4, -.6}, {.4, -.6}, {.5, -.2}, {0, 0}, {-.6, 0}, {-.7, -.35}, {-.8, .4}, {-1.4, .8}, {-1.9, .3}}, -2.1},
        {"tah", {{0, 0}, {-.4, -.5}, {.3, -.6}, {.4, -.1}, {-.3, 0}, {-.8, 0}}, -.8},
        {"ain", {{0, -.9}, {-.4, -1}, {-.55, -.7}, {-.1, -.5}, {-.6, -.2}, {-.7, .6}, {-.1, 1}, {.3, .8}}, -1},
        {"ain-medial", {{0, 0}, {-.3, -.1}, {-.65, -.6}, {-.1, -.6}, {-.4, -.1}, {-.8, 0}}, -.8},
        {"feh", {{0, -.3}, {-.3, -.7}, {-.5, -.3}, {-.2, -.15}, {0, -.4}, {-.1, 0}, {-1, .05}, {-1.8, 0}, {-1.9, -.4}}, -2},
        {"qaf", {{0, -.3}, {-.3, -.7}, {-.5, -.3}, {-.2, -.15}, {.0, -.4}, {-.05, .4}, {-.6, .8}, {-1.2, .4}, {-1.2, -.1}}, -1.4},
        {"kaf-medial", {{0, 0}, {-.2, 0}, {-.6, -.7}, {.1, -1.6}, {-.6, -.7}, {-.4, 0}, {-.9, 0}}, -.9},
        {"lam", {{0, -2}, {0, -.3}, {-.1, .4}, {-.6, .7}, {-1.1, .3}, {-1.1, -.1}}, -1.3},
        {"lam-medial", {{0, 0}, {-.3, -.1}, {-.35, -2}, {-.4, -.1}, {-.8, 0}}, -.8},
        {"meem", {{0, 0}, {-.3, -.45}, {-.6, -.1}, {-.2, .1}, {-.6, .05}, {-.8, .3}, {-.8, 1.3}}, -1},
        {"noon", {{0, -.6}, {0, .1}, {-.5, .6}, {-1.1, .3}, {-1.2, -.3}}, -1.4},
        {"heh-medial", {{0, 0}, {-.3, -.6}, {-.7, -.3}, {-.3, 0}, {-.2, .4}, {-.6, .3}, {-.5, 0}, {-1, 0}}, -1},
        {"waw", {{0, -.3}, {-.3, -.7}, {-.5, -.3}, {-.2, -.1}, {0, -.4}, {-.1, .3}, {-.7, .7}}, -.8},
        {"yeh", {{.1, -.5}, {-.3, -.7}, {-.4, -.3}, {.0, .1}, {-.4, .6}, {-1.2, .5}, {-1.4, -.1}}, -1.6},
        {"lam-alef", {{0, -2}, {-.3, -.3}, {-.8, 0}, {-.9, -.4}, {-.4, -.5}, {-.1, -.1}, {-.9, -1.9}}, -1.2}};
    return g;
}

Points writeWord(const QVector<Glyph>& alphabet, int letters, QString& what, R& r) {
    Points c;
    QPointF at;
    for (int i = 0; i < letters; ++i) {
        const Glyph& g = alphabet[int(r.bounded(quint32(alphabet.size())))];
        what += QString::fromLatin1(g.name) + (letters > 1 ? QStringLiteral(" ") : QString());
        for (const auto& p : g.p) c << at + p + QPointF(gauss(r), gauss(r)) * 0.045;
        at.rx() += g.advance * uniform(r, 0.85, 1.15);
    }
    const double slant = uniform(r, -.1, .45), wide = uniform(r, .75, 1.3), height = std::exp(uniform(r, std::log(9.), std::log(70.)));
    const double angle = uniform(r, -8, 8);
    for (auto& p : c) p = turned({(p.x() * wide - p.y() * slant) * height, p.y() * height}, angle);
    const Points s = spline(c);
    return byHand(s, height * 2, uniform(r, .002, .012), 0, r);
}

Points zigzag(double w, double h, int sweeps, double jitter, R& r) {      // sweeps run along x
    Points c;
    const bool leaning = chance(r, .5);
    for (int i = 0; i <= sweeps; ++i) {
        const double y = (double(i) / sweeps - .5) * h + gauss(r) * h / sweeps * .15;
        c << QPointF((i % 2 ? .5 : -.5) * w * (1 + gauss(r) * jitter), y);
        if (!leaning && i < sweeps && i > 0) c << QPointF(c.last().x(), y + h / sweeps * .45);
    }
    return c;
}

}  // namespace

double uniform(R& r, double a, double b) { return a + (b - a) * r.generateDouble(); }

QVector<QPointF> byHand(const Points& path, double size, double shake, double rounding, R& r, bool holdAtEnd) {
    const double total = length(path);
    const int n = 1200;
    Points p = resampled(path, n);
    if (p.isEmpty()) return path;
    // Rounded corners: average over a short stretch
    if (const int w = int(rounding * size / total * n); w > 0) {
        for (int pass = 0; pass < 2; ++pass) {
            const Points q = p;
            for (int i = 0; i < n; ++i) {
                const int k = std::min({w, i, n - 1 - i});
                QPointF s;
                for (int j = i - k; j <= i + k; ++j) s += q[j];
                p[i] = s / (2 * k + 1);
            }
        }
    }
    // Shaking: slow waves in both directions
    double wave[2][4][3];
    for (auto& axis : wave) for (auto& v : axis) {
        v[0] = uniform(r, 1.2, 9) * std::max(1.0, total / size / 3);   // periods along the line
        v[1] = uniform(r, 0, 6.28);
        v[2] = gauss(r) * shake * size * .7 / std::sqrt(v[0]) * 1.6;
    }
    for (int i = 0; i < n; ++i) for (int k = 0; k < 4; ++k) {
        const double t = 6.2831853 * i / n;
        p[i] += QPointF(wave[0][k][2] * std::sin(wave[0][k][0] * t + wave[0][k][1]),
                        wave[1][k][2] * std::sin(wave[1][k][0] * t + wave[1][k][1]));
    }
    // Uneven speed: slower at both ends and in waves
    const int samples = int(std::clamp(total / size * uniform(r, 16, 60), 24., 700.));
    Points out;
    const double a = uniform(r, .1, .6), f = uniform(r, 1, 5), ph = uniform(r, 0, 6.28);
    QVector<double> at{0};
    for (int i = 1; i < samples; ++i) {
        const double t = double(i) / samples, ends = std::min(1.0, .25 + 5 * std::min(t, 1 - t));
        at << at.last() + ends * (1 + a * std::sin(6.28 * f * t + ph));
    }
    const double tremor = std::min(.45, size * .004);
    for (const double t : at) {
        const double k = t / at.last() * (n - 1);
        const int i = std::min(int(k), n - 2);
        out << p[i] + (p[i + 1] - p[i]) * (k - i) + QPointF(gauss(r), gauss(r)) * tremor;
    }
    if (holdAtEnd) {
        const QPointF e = out.last();
        for (int i = 0, m = 40 + int(r.bounded(60)); i < m; ++i) out << e + QPointF(gauss(r), gauss(r)) * std::min(.5, size * .004);
    }
    return out;
}

const char* name(Truth t) {
    static const char* n[] = {"line", "arrow", "arrow, separate head", "arrow, two heads", "circle", "ellipse", "triangle",
                              "square", "rectangle", "diamond", "other four-sided", "pentagon", "hexagon"};
    return n[int(t)];
}
const char* name(Negative t) {
    static const char* n[] = {"Latin letter", "Latin word", "Arabic letter", "Arabic word", "underline",
                              "repeated underline", "hatching", "shading", "cross shading"};
    return n[int(t)];
}

Drawing drawShape(Truth t, R& r) {
    Drawing d;
    d.truth = t;
    d.size = std::exp(uniform(r, std::log(28.), std::log(1500.)));
    const QPointF at(uniform(r, -2000, 2000), uniform(r, -2000, 2000));
    const bool upright = chance(r, .6);
    const double angle = upright ? gauss(r) * 2 : uniform(r, 0, 360);
    const double shake = uniform(r, .002, .013);

    if (t <= Truth::DoubleArrow) {
        const double a = upright && chance(r, .5) ? 90 * double(r.bounded(4)) + gauss(r) * 2 : uniform(r, 0, 360);
        const QPointF from = at, dir = turned({1, 0}, a), to = at + dir * d.size;
        d.ideal = {from, to};
        const double barb = d.size * uniform(r, .1, .38), open = uniform(r, 22, 52);
        // drawn: 0 back over the tip, 1 as a triangle, 2 along the back of the head
        const auto head = [&](QPointF tip, QPointF back, bool reversed) {
            const double side = chance(r, .5) ? 1 : -1;
            const auto one = [&](double s) {
                return tip + turned(back, s * (open + gauss(r) * 4)) * barb * (1 + gauss(r) * .1);
            };
            const QPointF x = one(side), y = one(-side), again = tip + QPointF(gauss(r), gauss(r)) * barb * .05;
            Points h;
            switch (r.bounded(5)) {
            case 0: h = {x, y, again}; break;
            default: h = {x, again, y}; break;
            }
            if (reversed) std::reverse(h.begin(), h.end());
            return h;
        };
        const double round = uniform(r, 0, .08) * barb / d.size;
        if (t == Truth::Line) {
            Points p{from, to};
            if (chance(r, .25)) p.prepend(from + turned(dir, uniform(r, 100, 250)) * d.size * uniform(r, .005, .03));
            if (chance(r, .25)) p.append(to + turned(dir, uniform(r, 100, 250)) * d.size * uniform(r, .005, .03));
            // Many lines bend a little
            const QPointF bend = turned(dir, 90) * gauss(r) * d.size * .012;
            if (p.size() == 2) p = spline({from, (from + to) / 2 + bend, to});
            d.points = byHand(p, d.size, shake, 0, r);
        } else if (t == Truth::Arrow) {
            Points p{from, to};
            p << head(to, -dir, false);
            d.points = byHand(p, d.size, shake * .7, round, r);
        } else if (t == Truth::DoubleArrow) {
            Points p;
            if (chance(r, .5)) {      // head, line, head
                p << head(from, dir, true) << from << to << head(to, -dir, false);
            } else {                  // line, head, back along the line, other head
                p << from << to << head(to, -dir, false) << to << from << head(from, dir, false);
            }
            d.points = byHand(p, d.size, shake * .7, round, r);
        } else {
            const qint64 ended = 5'000'000;
            const bool atEnd = chance(r, .75);
            d.previous = PreviousLine{newId(), from, to, ended};
            const QPointF slip = QPointF(gauss(r), gauss(r)) * barb * .1;
            Points p = atEnd ? head(to + slip, -dir, false) : head(from + slip, dir, false);
            const QPointF tip = (atEnd ? to : from) + slip;
            if (p.size() == 3 && dist(p[2], tip) < barb * .3) p.prepend(p[2]);   // a triangle starts at the tip
            d.points = byHand(p, barb * 1.5, shake, round, r);
        }
        return d;
    }

    Points v;
    const auto regular = [&](int n, double first) {
        Points p;
        for (int i = 0; i < n; ++i) p << turned({.5, 0}, first + 360.0 * i / n);
        return p;
    };
    const auto shaken = [&](double by) { for (auto& p : v) p += QPointF(gauss(r), gauss(r)) * by; };
    const double aspect = uniform(r, 1.35, 4);
    switch (t) {
    case Truth::Circle: case Truth::Ellipse: {
        const double b = t == Truth::Circle ? .5 * (1 + gauss(r) * .025) : .5 / aspect, start = uniform(r, 0, 360);
        const double over = uniform(r, -28, 40);      // gap or overshoot in degrees
        Points p;
        for (int i = 0; i <= 200; ++i) {
            const double g = radians(start + (360 + over) * i / 200), drift = 1 + .04 * (i / 200.0 - .5) * uniform(r, .9, 1.1);
            p << QPointF(.5 * std::cos(g), b * std::sin(g)) * drift;
        }
        if (chance(r, .5)) std::reverse(p.begin(), p.end());
        d.points = byHand(place(p, d.size, angle, at), d.size, shake, 0, r);
        for (int i = 0; i < 120; ++i) v << QPointF(.5 * std::cos(i * .05236), b * std::sin(i * .05236));
        d.ideal = place(v, d.size, angle, at);
        return d;
    }
    case Truth::Triangle:
        do {
            v.clear();
            if (chance(r, .6)) { v = regular(3, -90); for (auto& p : v) p.ry() *= uniform(r, .75, 1.4); shaken(.02); }
            else for (int i = 0; i < 3; ++i) v << QPointF(uniform(r, -.5, .5), uniform(r, -.5, .5));
        } while (std::abs(signedArea(v)) < .12 || [&] {
            for (int i = 0; i < 3; ++i) if (angleBetween(v[(i + 1) % 3] - v[i], v[(i + 2) % 3] - v[i]) < 28) return true;
            return false; }());
        break;
    case Truth::Square: v = {{-.36, -.36}, {.36, -.36}, {.36, .36}, {-.36, .36}}; shaken(.009); break;
    case Truth::Rectangle: {
        const double h = .48 / aspect;
        v = {{-.48, -h}, {.48, -h}, {.48, h}, {-.48, h}}; shaken(.007); break;
    }
    case Truth::Diamond: {
        const double h = .5 / uniform(r, 1, 2.2);
        v = {{0, -h}, {.5, 0}, {0, h}, {-.5, 0}}; if (chance(r, .4)) for (auto& p : v) p = {p.y(), p.x()}; shaken(.008); break;
    }
    case Truth::Quad:
        switch (r.bounded(3)) {
        case 0: { const double s = uniform(r, .14, .3), h = uniform(r, .2, .4); v = {{-.5 + s, -h}, {.5 - s, -h}, {.5, h}, {-.5, h}}; break; }
        case 1: { const double s = uniform(r, .16, .3), h = uniform(r, .18, .3); v = {{-.5 + s, -h}, {.5, -h}, {.5 - s, h}, {-.5, h}}; break; }
        default: { const double u = uniform(r, .15, .25), w = uniform(r, .3, .42); v = {{0, -u}, {w, 0}, {0, .55}, {-w, 0}}; break; }
        }
        shaken(.008);
        break;
    case Truth::Pentagon: v = regular(5, -90); shaken(.013); break;
    default: v = regular(6, chance(r, .5) ? 0 : 30); shaken(.011); break;
    }
    if (chance(r, .5)) std::reverse(v.begin(), v.end());
    v = place(v, d.size, t == Truth::Diamond && !upright ? uniform(r, -90, 90) : angle, at);
    d.ideal = v;
    // Start in a corner, or sometimes in the middle of a side; end early or go too far.
    const int n = int(v.size()), first = int(r.bounded(quint32(n)));
    Points p;
    const double inside = chance(r, .3) ? uniform(r, .2, .8) : 0;
    p << v[first] + (v[(first + 1) % n] - v[first]) * inside;
    for (int i = 1; i <= n; ++i) if (i < n || inside > 0) p << v[(first + i) % n];
    const double around = length(p) + dist(p.last(), p.first());
    const double over = uniform(r, -.06, .06) * around;
    if (over >= 0) {
        const QPointF begin = p[0], next = p[1];
        p << begin + QPointF(gauss(r), gauss(r)) * d.size * .012;
        p << p.last() + unit(next - begin) * std::min(over, dist(begin, next) * .5);
        if (chance(r, .5)) { p.removeLast(); p.last() += unit(p.last() - p[p.size() - 2]) * std::min(over, .05 * d.size); }
    } else {
        const QPointF last = p.last(), way = p.first() - last;
        p << last + way * std::max(.3, 1 + over / norm(way));
    }
    d.points = byHand(p, d.size, shake, uniform(r, 0, .035), r);
    return d;
}

NegativeDrawing drawNegative(Negative k, R& r) {
    NegativeDrawing d;
    d.what = QString::fromLatin1(name(k)) + QStringLiteral(": ");
    const double size = std::exp(uniform(r, std::log(30.), std::log(500.))), angle = chance(r, .5) ? gauss(r) * 3 : uniform(r, 0, 360);
    const QPointF at(uniform(r, -500, 500), uniform(r, -500, 500));
    // Something older in exactly the same place: the hardest case for writing.
    const auto lineBelow = [&] {
        QRectF b(d.points.first(), QSizeF(0, 0));
        for (const auto& p : d.points) b |= QRectF(p - QPointF(.01, .01), QSizeF(.02, .02));
        const QPointF c = b.center();
        d.below = byHand({c - QPointF(b.width() * .35, 0), c + QPointF(b.width() * .35, 0)}, b.width(), .005, 0, r, false);
    };
    switch (k) {
    case Negative::LatinLetter: d.points = writeWord(latin(), 1, d.what, r); lineBelow(); break;
    case Negative::LatinWord: d.points = writeWord(latin(), 2 + int(r.bounded(6)), d.what, r); lineBelow(); break;
    case Negative::ArabicLetter: d.points = writeWord(arabic(), 1, d.what, r); lineBelow(); break;
    case Negative::ArabicWord: d.points = writeWord(arabic(), 2 + int(r.bounded(4)), d.what, r); lineBelow(); break;
    case Negative::Underline: {              // one line, a wave, or there and back
        Points c;
        const int kind = int(r.bounded(3));
        if (kind == 0) c = {{-.5, 0}, {.5, 0}};
        else if (kind == 1) for (int i = 0; i <= 24; ++i) c << QPointF(i / 24.0 - .5, (i % 2 ? .02 : -.02));
        else c = {{-.5, 0}, {.5, .01}, {-.45, .035}};
        d.points = byHand(place(kind == 1 ? spline(c) : c, size, gauss(r) * 3, at), size, .005, 0, r, false);
        lineBelow();
        break;
    }
    case Negative::RepeatedUnderline: {      // over an underline that is already there
        const int sweeps = 3 + int(r.bounded(8));
        const Points c = zigzag(1, uniform(r, .0, .05), sweeps, .03, r);
        d.points = byHand(place(c, size, gauss(r) * 3, at), size, .004, .01, r, false);
        lineBelow();
        break;
    }
    case Negative::Hatching: {               // separate parallel lines joined loosely, wide apart
        const int sweeps = 5 + int(r.bounded(8));
        const double w = uniform(r, .15, .35);
        d.points = byHand(place(zigzag(w, 1, sweeps, .06, r), size, angle, at), size, .005, .01, r, false);
        // an older outline around it
        const double x = w / 2 * 1.02;
        d.below = byHand(place({{-x, -.5}, {x, -.5}, {x, .5}, {-x, .5}, {-x, -.5}}, size, angle, at), size, .003, .005, r, false);
        break;
    }
    default: {                               // filling a drawn shape, or a second layer over older shading
        const double h = uniform(r, .4, 1);
        const int sweeps = 10 + int(r.bounded(18));
        d.points = byHand(place(zigzag(1, h, sweeps, .025, r), size, angle, at), size, .004, .005, r, false);
        if (k == Negative::Shading) {
            const double x = .5 * uniform(r, .97, 1.06), y = h / 2 * uniform(r, .98, 1.08);
            d.below = byHand(place({{-x, -y}, {x, -y}, {x, y}, {-x, y}, {-x, -y}}, size, angle, at), size, .004, .01, r, false);
        } else {
            const double turnedBy = uniform(r, 40, 90) * (chance(r, .5) ? 1 : -1);
            d.below = byHand(place(zigzag(uniform(r, .6, 1), uniform(r, .6, 1) * h, 8 + int(r.bounded(16)), .04, r), size, angle + turnedBy, at),
                             size, .004, .005, r, false);
        }
        break;
    }
    }
    return d;
}

NegativeDrawing drawShapeLikeLetter(R& r) {
    static const QVector<Glyph> g{
        {"o", {{.6, -.95}, {.35, -1}, {.05, -.5}, {.4, 0}, {.75, -.5}, {.5, -.97}}, 1}, {"l", {{.3, -2}, {.02, 0}}, 1},
        {"0", {{.5, -1.95}, {.1, -1.4}, {.1, -.5}, {.4, 0}, {.75, -.7}, {.7, -1.5}, {.45, -1.95}}, 1},
        {"alef", {{0, -2}, {-.03, -1}, {0, 0}}, 1}, {"dash", {{0, -.5}, {.8, -.5}}, 1}};
    NegativeDrawing d;
    d.points = writeWord(g, 1, d.what, r);
    return d;
}

QVector<QPointF> drawScribble(const QRectF& over, double angle, R& r) {
    // The object's extent along and across the sweeps
    double w = 0, h = 0;
    for (const auto& c : {over.topLeft(), over.topRight()}) {
        const QPointF q = turned(c - over.center(), -angle);
        w = std::max(w, std::abs(q.x()) * 2); h = std::max(h, std::abs(q.y()) * 2);
    }
    w *= uniform(r, 1.08, 1.4); h *= uniform(r, 1.05, 1.35);
    h = std::max(h, w * .22);
    w = std::max(w, h * .35);
    const double gap = std::clamp(w * uniform(r, .06, .14), 1.0, 60.0);
    const int sweeps = std::clamp(int(h / gap), std::max(7, int(std::ceil(5.2 * std::hypot(w, h) / w))), 60);
    // Sweeps of the wrist are slightly curved and not all equally long.
    Points c = resampled(zigzag(w, h, sweeps, uniform(r, .03, .1), r), sweeps * 24);
    const double bend = uniform(r, -.11, .11) * w;
    for (auto& p : c) p.ry() += bend * (4 * p.x() * p.x() / (w * w) - .5);
    const QPointF slip(gauss(r) * w * .015, gauss(r) * h * .015);
    return byHand(place(c, 1, angle, over.center() + slip), std::hypot(w, h), uniform(r, .002, .01), uniform(r, 0, .02), r, false);
}

Object strokeObject(const Points& world, Texture t) {
    StrokeData s{t, 0xff000000, 3, {}};
    for (const auto& p : world) s.points << InkPoint{float(p.x()), float(p.y()), .5f};
    Object o;
    o.data = s;
    return *recentred(std::move(o));
}

}  // namespace wbtest
