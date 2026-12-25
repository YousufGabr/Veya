#include "Mesh.h"
#include <QLineF>
#include <algorithm>
#include <array>
#include <cmath>
#include <mapbox/earcut.hpp>

namespace wb::render {
namespace {
constexpr int Line = 0, Outer = 1, Inner = 2, FlatEnd = 3;   // flags, see line.glsl
QPointF left(QPointF d) { return {-d.y(), d.x()}; }
double dot(QPointF a, QPointF b) { return QPointF::dotProduct(a, b); }
double cross(QPointF a, QPointF b) { return a.x() * b.y() - a.y() * b.x(); }
double length(QPointF p) { return std::hypot(p.x(), p.y()); }
quint8 byte(double v) { return quint8(std::clamp(v, 0.0, 1.0) * 255 + 0.5); }

double area(const QPolygonF& r) {
    double a = 0;
    for (qsizetype i = 0, n = r.size(), j = n - 1; i < n; j = i++) a += cross(r[j], r[i]);
    return a / 2;
}
double perimeter(const QPolygonF& r) {
    double l = 0;
    for (qsizetype i = 0, n = r.size(), j = n - 1; i < n; j = i++) l += length(r[i] - r[j]);
    return l;
}
QPolygonF cleaned(const QPolygonF& in, double tolerance) {
    QPolygonF out;
    out.reserve(in.size());
    for (const auto& p : in) if (out.isEmpty() || length(p - out.last()) > 1e-5) out << p;
    while (out.size() > 1 && length(out.first() - out.last()) <= 1e-5) out.removeLast();
    if (tolerance < 0.3 || out.size() < 8) return out;
    QPolygonF few;                                            // far away: leave out points that change nothing
    few.reserve(out.size() / 2);
    few << out.first();
    for (qsizetype i = 1, from = 0; i < out.size(); ++i) {
        const QPointF a = few.last(), b = out[(i + 1) % out.size()];
        const double l = length(b - a);
        double worst = 0;
        for (qsizetype k = from + 1; k <= i && worst <= tolerance; ++k)
            worst = std::max(worst, l > 1e-9 ? std::abs(cross(out[k] - a, b - a)) / l : length(out[k] - a));
        if (worst > tolerance || i - from > 24) { few << out[i]; from = i; }
    }
    return few.size() >= 3 ? few : out;
}
bool contains(const QPolygonF& r, QPointF p) {
    bool in = false;
    for (qsizetype i = 0, n = r.size(), j = n - 1; i < n; j = i++) {
        const QPointF a = r[i], b = r[j];
        if ((a.y() > p.y()) != (b.y() > p.y()) && p.x() < (b.x() - a.x()) * (p.y() - a.y()) / (b.y() - a.y()) + a.x()) in = !in;
    }
    return in;
}
}  // namespace

quint64 nextResourceId() {
    static std::atomic<quint64> n{0};
    return ++n;
}
Pipe pipeOf(Texture t) { return t == Texture::Pencil ? Pipe::Pencil : t == Texture::Highlighter ? Pipe::Marker : Pipe::Solid; }

Placement Placement::of(const Object& o, QPointF from) {
    Placement p;
    if (o.rotation != 0) { const double r = o.rotation * M_PI / 180; p.c = std::cos(r); p.s = std::sin(r); }
    p.x = o.origin.x() - from.x();
    p.y = o.origin.y() - from.y();
    return p;
}

QVector<QVector<QPolygonF>> nested(const QVector<QPolygonF>& rings) {
    const qsizetype n = rings.size();
    if (n == 0) return {};
    if (n == 1) return {rings};
    QVector<QRectF> box(n);
    QVector<double> size(n);
    for (qsizetype i = 0; i < n; ++i) { box[i] = rings[i].boundingRect(); size[i] = std::abs(area(rings[i])); }
    QVector<int> depth(n, 0);
    QVector<qsizetype> parent(n, -1);
    for (qsizetype i = 0; i < n; ++i) for (qsizetype j = 0; j < n; ++j) {
        if (i == j || size[j] <= size[i] || !box[j].contains(box[i].center()) || !box[j].adjusted(-1e-6, -1e-6, 1e-6, 1e-6).contains(box[i])) continue;
        // The middle of an edge touches another ring less often than a corner does.
        if (!contains(rings[j], (rings[i][0] + rings[i][1]) / 2)) continue;
        ++depth[i];
        if (parent[i] < 0 || size[j] < size[parent[i]]) parent[i] = j;
    }
    QVector<QVector<QPolygonF>> out;
    QVector<qsizetype> where(n, -1);
    for (qsizetype i = 0; i < n; ++i) if (depth[i] % 2 == 0) { where[i] = out.size(); out << QVector<QPolygonF>{rings[i]}; }
    for (qsizetype i = 0; i < n; ++i) if (depth[i] % 2 == 1 && parent[i] >= 0 && where[parent[i]] >= 0) out[where[parent[i]]] << rings[i];
    return out;
}

MeshBuilder::Open& MeshBuilder::open(Pipe p) {
    if (m_parts.empty() || m_parts.back().pipe != p) {
        m_parts.push_back({p, {}, {}, {}});
        m_rangePart = -1;
    }
    m_now = &m_parts.back();
    if (m_rangePart < 0) { m_rangePart = int(m_parts.size()) - 1; m_rangeFirst = m_now->i.size(); }
    return *m_now;
}

quint32 MeshBuilder::put(QPointF at, QPointF pad, double half, double side, int flags, double pressure) {
    const QPointF p = m_place.map(at), d = m_place.turn(pad);
    PencilVertex v;
    v.x = float(p.x()); v.y = float(p.y());
    v.padX = float(d.x()); v.padY = float(d.y());
    v.half = float(std::min(half, 60000.0)); v.side = float(side);
    v.r = quint8(qRed(m_color)); v.g = quint8(qGreen(m_color)); v.b = quint8(qBlue(m_color)); v.a = quint8(qAlpha(m_color));
    v.pressure = byte(pressure); v.flags = quint8(flags); v.unused[0] = v.unused[1] = 0;
    if (m_now->pipe != Pipe::Pencil) { m_now->v.push_back(v); return quint32(m_now->v.size() - 1); }
    v.grainX = float(at.x() + m_grain.x()); v.grainY = float(at.y() + m_grain.y());
    v.cosine = float(m_place.c); v.sine = float(m_place.s);
    m_now->p.push_back(v);
    return quint32(m_now->p.size() - 1);
}

void MeshBuilder::simplify(QVector<RibbonPoint>& r) const {
    if (r.size() < 3) return;
    QVector<RibbonPoint> out;
    out.reserve(r.size() / 3 + 2);
    out << r.first();
    for (qsizetype i = 1, from = 0; i + 1 < r.size(); ++i) {
        const auto &a = r[from], &b = r[i + 1];
        const QPointF d = b.center - a.center;
        const double l = length(d);
        double worst = 0;
        for (qsizetype k = from + 1; k <= i && worst <= m_tolerance; ++k) {
            const QPointF q = r[k].center - a.center;
            const double t = l > 1e-9 ? std::clamp(dot(q, d) / (l * l), 0.0, 1.0) : 0;
            worst = std::max(worst, length(q - d * t) + std::abs(r[k].halfWidth - (a.halfWidth + (b.halfWidth - a.halfWidth) * t)));
        }
        if (worst > m_tolerance || i - from > 32) { out << r[i]; from = i; }
    }
    out << r.last();
    // The old normals no longer fit the longer pieces.
    const auto dir = [&](qsizetype i) {
        const QPointF d = out[i + 1].center - out[i].center;
        const double l = length(d);
        return l > 1e-9 ? d / l : left(-out[i].normal.toPointF());
    };
    QPointF before = dir(0);
    for (qsizetype i = 0; i < out.size(); ++i) {
        const QPointF next = i + 1 < out.size() ? dir(i) : before;
        QPointF m = left(before) + left(next);
        const double l = length(m);
        m = l > 0.2 ? m / l : left(before);
        out[i].normal = QVector2D(float(m.x()), float(m.y()));
        before = next;
    }
    r = std::move(out);
}

void MeshBuilder::ribbon(const Ribbon& in, const StrokeData& s, const Placement& place, QPointF grain, bool startCap, bool endCap) {
    open(pipeOf(s.texture));
    m_color = s.color; m_place = place; m_grain = grain;
    QVector<RibbonPoint> r = in.points;
    if (m_tolerance > 0.3) simplify(r);
    const qsizetype n = r.size();
    if (n == 0) return;
    const auto normal = [&](qsizetype i) { return r[i].normal.toPointF(); };
    const auto steps = [&](double half, double angle) {      // corners of a round end or turn
        const double step = 2 * std::acos(1 - std::clamp(m_tolerance / std::max(half, 1e-6), 1e-4, 0.3));
        return std::clamp(int(std::ceil(angle / step)), 1, 64);
    };
    // Part of a circle around point i, from direction d, turning by the angle.
    const auto fan = [&](qsizetype i, QPointF d, double angle) {
        const auto& p = r[i];
        const int c = std::max(steps(p.halfWidth, std::abs(angle)), std::abs(angle) > 2 ? 4 : 1);
        const quint32 middle = put(p.center, {}, p.halfWidth, 0, Line, p.pressure);
        quint32 last = 0;
        for (int k = 0; k <= c; ++k) {
            const double a = angle * k / c, co = std::cos(a), si = std::sin(a);
            const QPointF e(d.x() * co - d.y() * si, d.x() * si + d.y() * co);
            const quint32 v = put(p.center + e * p.halfWidth, e, p.halfWidth, 1, Line, p.pressure);
            if (k) triangle(middle, last, v);
            last = v;
        }
    };
    const auto section = [&](qsizetype i, QPointF m, QPointF along = {}, int flags = Line) {   // returns the first of two
        const auto& p = r[i];
        const quint32 a = put(p.center + m * p.halfWidth, m + along, p.halfWidth, 1, flags, p.pressure);
        put(p.center - m * p.halfWidth, along - m, p.halfWidth, -1, flags, p.pressure);
        return a;
    };
    const auto quad = [&](quint32 a, quint32 b) { triangle(a, a + 1, b); triangle(b, a + 1, b + 1); };

    // Directions of the pieces with a length.
    const double same = 1e-6;
    qsizetype first = 0;
    while (first + 1 < n && length(r[first + 1].center - r[first].center) <= same) ++first;
    if (first + 1 >= n) {                                    // a dot
        if (startCap || endCap) fan(0, {1, 0}, 2 * M_PI);
        return;
    }
    const auto unit = [](QPointF d) { return d / length(d); };
    QPointF dir = unit(r[first + 1].center - r[first].center);
    const auto facing = [](QPointF m, QPointF d) { return dot(m, left(d)) < 0 ? -m : m; };   // always the left side

    QPointF m = facing(normal(first), dir);
    if (dot(m, left(dir)) < 0.9) m = left(dir);
    quint32 last;
    if (startCap && !in.roundCaps) {
        const quint32 outer = section(first, m, -dir, FlatEnd);
        last = section(first, m, dir);
        quad(outer, last);
    } else {
        if (startCap) fan(first, m, M_PI);
        last = section(first, m);
    }
    const double tight = m_tolerance > 0.3 ? 0.9 : 0.966;    // half of the largest turn without a round corner
    for (qsizetype i = first + 1; i < n; ++i) {
        qsizetype end = i;                                   // points i to end share one place
        while (end + 1 < n && length(r[end + 1].center - r[i].center) <= same) ++end;
        const bool final = end + 1 >= n;
        if (final) {
            m = facing(normal(i), dir);
            if (dot(m, left(dir)) < 0.9) m = left(dir);
            if (endCap && !in.roundCaps) {
                const quint32 inner = section(i, m, -dir), outer = section(i, m, dir, FlatEnd);
                quad(last, inner);
                quad(inner, outer);
            } else {
                quad(last, section(i, m));
                if (endCap) fan(i, -m, M_PI);
            }
            return;
        }
        const QPointF next = unit(r[end + 1].center - r[end].center);
        m = facing(normal(i), dir);
        if (end == i && dot(m, left(dir)) >= tight && dot(m, left(next)) >= tight) {
            const quint32 v = section(i, m);
            quad(last, v);
            last = v;
        } else {                                             // a corner: round on the outside
            const double angle = std::atan2(cross(dir, next), dot(dir, next));
            quad(last, section(i, left(dir)));
            if (std::abs(angle) > 1e-4) fan(i, angle > 0 ? -left(dir) : left(dir), angle);
            last = section(end, left(next));
        }
        dir = next;
        i = end;
    }
}

void MeshBuilder::area(const QVector<QPolygonF>& rings, Pipe pipe, QRgb color, const Placement& place, double half, QPointF grain, double pressure) {
    open(pipe);
    m_color = color; m_place = place; m_grain = grain;
    QVector<QPolygonF> clean;
    for (const auto& r : rings) { auto c = cleaned(r, m_tolerance); if (c.size() >= 3 && std::abs(render::area(c)) > 1e-9) clean << c; }
    using P = std::array<double, 2>;
    for (const auto& group : nested(clean)) {
        std::vector<std::vector<P>> shape;
        std::vector<quint32> index;                          // earcut's numbering to ours
        double net = 0, around = 0;
        for (qsizetype k = 0; k < group.size(); ++k) {
            net += (k ? -1 : 1) * std::abs(render::area(group[k]));
            around += perimeter(group[k]);
        }
        const double h = half > 0 ? half : std::max(net, 0.0) / std::max(around, 1e-9);
        for (qsizetype k = 0; k < group.size(); ++k) {
            const QPolygonF& r = group[k];
            const qsizetype n = r.size();
            const double sign = (render::area(r) > 0) == (k == 0) ? -1 : 1;   // makes normals point out of the filled area
            std::vector<P> ring;
            quint32 firstPair = 0, lastPair = 0;
            for (qsizetype i = 0; i < n; ++i) {
                const QPointF a = r[i] - r[(i + n - 1) % n], b = r[(i + 1) % n] - r[i];
                const QPointF na = left(a) / length(a) * sign, nb = left(b) / length(b) * sign;
                QPointF m = na + nb;
                const double d = 1 + dot(na, nb);
                m = d > 0.25 ? m / d : (length(m) > 1e-6 ? m / length(m) * 2 : na);
                const quint32 in = put(r[i], -m, h, 0, Inner, pressure);
                put(r[i], m, h, 0, Outer, pressure);
                index.push_back(in);
                ring.push_back({r[i].x(), r[i].y()});
                if (i == 0) firstPair = in;
                else { triangle(lastPair, lastPair + 1, in); triangle(in, lastPair + 1, in + 1); }
                lastPair = in;
            }
            triangle(lastPair, lastPair + 1, firstPair);
            triangle(firstPair, lastPair + 1, firstPair + 1);
            shape.push_back(std::move(ring));
        }
        const auto fill = mapbox::earcut<quint32>(shape);
        for (size_t i = 0; i + 2 < fill.size(); i += 3) triangle(index[fill[i]], index[fill[i + 1]], index[fill[i + 2]]);
    }
}

void MeshBuilder::rect(const QRectF& r, QRgb c, const Placement& p) {
    area({QPolygonF{r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft()}}, Pipe::Solid, c, p, std::min(r.width(), r.height()) / 2);
}

void MeshBuilder::shadow(const QRectF& paper, const Placement& place) {
    open(Pipe::Solid);
    m_place = place;
    const QRectF r = paper.translated(0, ShadowDown);
    const QRgb dark = qRgba(0, 0, 0, qRound(ShadowDark * 255)), none = 0;
    const auto point = [&](QPointF p, QRgb c) { m_color = c; return put(p, {}, 60000, 0, Line, 0.5); };   // no edge to smooth
    const QPointF corner[] = {r.bottomRight(), r.bottomLeft(), r.topLeft(), r.topRight()};
    constexpr int Steps = 8;
    quint32 middle[4], first = 0, last = 0;
    for (int k = 0; k < 4; ++k) {                            // around the corners, clockwise from the right
        middle[k] = point(corner[k], dark);
        for (int i = 0; i <= Steps; ++i) {
            const double a = (k + double(i) / Steps) * M_PI / 2;
            const quint32 v = point(corner[k] + QPointF(std::cos(a), std::sin(a)) * ShadowBlur, none);
            if (i) triangle(middle[k], last, v);
            else if (k) { triangle(middle[k - 1], last, v); triangle(middle[k - 1], v, middle[k]); }
            else first = v;
            last = v;
        }
    }
    triangle(middle[3], last, first);
    triangle(middle[3], first, middle[0]);
    triangle(middle[0], middle[1], middle[2]);
    triangle(middle[0], middle[2], middle[3]);
}

void MeshBuilder::object(const Object& o, const IInkGeometry& ink, QPointF origin) {
    const Placement p = Placement::of(o, origin);
    if (const auto* s = o.as<StrokeData>()) ribbon(ink.ribbon(*s, m_tolerance), *s, p, s->grainOffset);
    else if (const auto* h = o.as<ShapeData>()) area(ink.outline(o, m_tolerance), pipeOf(h->texture), h->color, p, h->thickness / 2.0);
    else if (const auto* f = o.as<FragmentData>()) area(f->rings, pipeOf(f->texture), f->color, p, 0, f->grainOffset, f->grainPressure);
    endObject();
}

void MeshBuilder::endObject() {
    if (m_rangePart < 0) m_ranges.push_back({});
    else m_ranges.push_back({m_rangePart, quint32(m_rangeFirst), quint32(m_parts[m_rangePart].i.size() - m_rangeFirst)});
    m_rangePart = -1;
}

MeshPtr MeshBuilder::finish(const std::shared_ptr<Graveyard>& g) {
    auto m = std::make_shared<Mesh>(g);
    qsizetype vertexBytes = 0, count = 0;
    for (const auto& p : m_parts) {
        const size_t n = p.pipe == Pipe::Pencil ? p.p.size() : p.v.size();
        if (n > 65535) m->shortIndices = false;
        vertexBytes += qsizetype(n * (p.pipe == Pipe::Pencil ? sizeof(PencilVertex) : sizeof(Vertex)));
        count += qsizetype(p.i.size());
    }
    m->vertices.reserve(vertexBytes);
    m->indices.resize(count * (m->shortIndices ? 2 : 4));
    quint32 at = 0;
    for (const auto& p : m_parts) {
        m->parts.push_back({p.pipe, quint32(m->vertices.size()), at, quint32(p.i.size())});
        if (p.pipe == Pipe::Pencil) m->vertices.append(reinterpret_cast<const char*>(p.p.data()), qsizetype(p.p.size() * sizeof(PencilVertex)));
        else m->vertices.append(reinterpret_cast<const char*>(p.v.data()), qsizetype(p.v.size() * sizeof(Vertex)));
        if (m->shortIndices) {
            auto* d = reinterpret_cast<quint16*>(m->indices.data()) + at;
            for (quint32 i : p.i) *d++ = quint16(i);
        } else if (!p.i.empty()) {
            memcpy(m->indices.data() + qsizetype(at) * 4, p.i.data(), p.i.size() * 4);
        }
        at += quint32(p.i.size());
    }
    m->ranges = std::move(m_ranges);
    m->bytes = m->vertices.size() + m->indices.size();
    return m;
}

}  // namespace wb::render
