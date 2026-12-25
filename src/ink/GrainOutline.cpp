// Pencil grain as polygons: marching squares over the grain function, cut off exactly at the outline.
#include "InkGeometry.h"
#include "Grain.h"
#include "InkTuning.h"
#include <unordered_map>

namespace wb::ink {
namespace {

struct Run { int first; int count; size_t at; };          // neighbouring grid points inside the outline
struct Row { std::vector<Run> runs; };

class Tracer {
public:
    Tracer(const QVector<QPolygonF>& rings, QRectF box, double h, QPointF shift, float pressure)
        : m_h(h), m_x(box.left() - h * 1.377), m_y(box.top() - h * 1.411), m_shift(shift) {
        m_cols = int((box.right() - m_x) / h) + 3;
        m_lines = int((box.bottom() - m_y) / h) + 3;
        m_across.resize(size_t(m_lines));
        m_down.resize(size_t(m_cols));
        for (const auto& r : rings) for (qsizetype i = 0, n = r.size(), j = n - 1; i < n; j = i++) {
            crossings(r[j].x(), r[j].y(), r[i].x(), r[i].y(), m_y, m_across);
            crossings(r[j].y(), r[j].x(), r[i].y(), r[i].x(), m_x, m_down);
        }
        for (auto& v : m_across) std::sort(v.begin(), v.end());
        for (auto& v : m_down) std::sort(v.begin(), v.end());
        m_rows.resize(size_t(m_lines));
        size_t count = 0;
        for (size_t j = 0; j < m_rows.size(); ++j) {
            const auto& c = m_across[j];
            for (size_t k = 0; k + 1 < c.size(); k += 2) {
                const int a = int(std::ceil((c[k] - m_x) / h)), b = int(std::ceil((c[k + 1] - m_x) / h));
                if (b > a) { m_rows[j].runs.push_back({a, b - a, count}); count += size_t(b - a); }
            }
        }
        m_pressure.assign(count, pressure);
    }

    // Each grid point takes the pressure of the nearest place on the line.
    void setPressure(const Ribbon& r) {
        std::vector<float> best(m_pressure.size(), INFINITY);
        const auto& p = r.points;
        for (qsizetype i = 0; i < p.size();) {
            const RibbonPoint& a = p[i];
            qsizetype k = std::min(i + 1, p.size() - 1);  // joins short pieces
            while (k + 1 < p.size() && QLineF(a.center, p[k].center).length() < double(a.halfWidth) * 0.4) ++k;
            const RibbonPoint& b = p[k];
            const QPointF d = b.center - a.center;
            const double l = QPointF::dotProduct(d, d), w = double(std::max(a.halfWidth, b.halfWidth)) * 1.1 + m_h;
            const int j0 = std::max(0, int((std::min(a.center.y(), b.center.y()) - w - m_y) / m_h));
            const int j1 = std::min(m_lines - 1, int((std::max(a.center.y(), b.center.y()) + w - m_y) / m_h) + 1);
            const int i0 = int((std::min(a.center.x(), b.center.x()) - w - m_x) / m_h), i1 = int((std::max(a.center.x(), b.center.x()) + w - m_x) / m_h) + 1;
            for (int j = j0; j <= j1; ++j) for (const Run& run : m_rows[size_t(j)].runs) {
                for (int c = std::max(i0, run.first); c <= std::min(i1, run.first + run.count - 1); ++c) {
                    const QPointF q = point(c, j) - a.center;
                    const double t = l > 0 ? std::clamp(QPointF::dotProduct(q, d) / l, 0.0, 1.0) : 0;
                    const QPointF e = q - d * t;
                    const float away = float(QPointF::dotProduct(e, e));
                    const size_t n = run.at + size_t(c - run.first);
                    if (away < best[n]) { best[n] = away; m_pressure[n] = a.pressure + (b.pressure - a.pressure) * float(t); }
                }
            }
            if (k == i || k == p.size() - 1) break;
            i = k;
        }
    }

    Paths64 trace() {
        m_on.resize(m_pressure.size());
        for (int j = 0; j < m_lines; ++j) for (const Run& r : m_rows[size_t(j)].runs)
            for (int i = 0; i < r.count; ++i) m_on[r.at + size_t(i)] = dark(point(r.first + i, j), m_pressure[r.at + size_t(i)]);
        for (int j = 0; j + 1 < m_lines; ++j) {
            const auto &u = m_rows[size_t(j)].runs, &d = m_rows[size_t(j) + 1].runs;
            size_t a = 0, b = 0;
            int next = 0;
            while (a < u.size() || b < d.size()) {        // all cells next to a grid point inside, once each
                const Run& r = b == d.size() || (a < u.size() && u[a].first <= d[b].first) ? u[a++] : d[b++];
                for (int i = std::max({next, r.first - 1, 0}); i < std::min(r.first + r.count, m_cols - 1); ++i) { cell(i, j); next = i + 1; }
            }
        }
        // Follow the pieces from edge to edge. Each edge is entered and left exactly once.
        Paths64 out;
        for (auto& [key, start] : m_links) {
            if (start.used) continue;
            Path64 loop;
            for (Link* l = &start; !l->used;) {
                l->used = true;
                loop.push_back(toUnits(l->from));
                const auto n = m_links.find(l->to);
                if (n == m_links.end()) break;
                l = &n->second;
            }
            if (loop.size() > 2) out.push_back(std::move(loop));
        }
        return out;
    }

private:
    struct Link { quint64 to; QPointF from; bool used; };

    // Where the edge crosses the grid lines v = origin + k h. Stores u.
    void crossings(double u0, double v0, double u1, double v1, double origin, std::vector<std::vector<double>>& out) const {
        if (v0 == v1) return;
        const double a = std::min(v0, v1), b = std::max(v0, v1);
        for (int k = std::max(0, int(std::ceil((a - origin) / m_h))); k < int(out.size()); ++k) {
            const double v = origin + k * m_h;
            if (v >= b) break;
            if (v >= a) out[size_t(k)].push_back(u0 + (u1 - u0) * (v - v0) / (v1 - v0));
        }
    }
    QPointF point(int i, int j) const { return {m_x + i * m_h, m_y + j * m_h}; }
    bool dark(QPointF p, float pressure) const { return grain(p + m_shift, pressure) >= 0.5f; }
    const size_t* find(int i, int j) const {
        for (const Run& r : m_rows[size_t(j)].runs)
            if (i < r.first) break;
            else if (i < r.first + r.count) { m_found = r.at + size_t(i - r.first); return &m_found; }
        return nullptr;
    }
    bool on(int i, int j) const { const size_t* n = find(i, j); return n && m_on[*n]; }

    // The point on the grid edge from a (dark and inside) to b (light or outside).
    QPointF border(int ai, int aj, int bi, int bj) const {
        QPointF a = point(ai, aj), b = point(bi, bj);
        const float pa = m_pressure[*find(ai, aj)];
        float pb = pa;
        if (const size_t* n = find(bi, bj)) pb = m_pressure[*n];
        else {                                            // cut off at the outline
            const bool flat = aj == bj;
            const auto& c = flat ? m_across[size_t(aj)] : m_down[size_t(ai)];
            const double from = flat ? a.x() : a.y(), to = flat ? b.x() : b.y();
            double cut = (from + to) / 2;
            const auto it = std::lower_bound(c.begin(), c.end(), from);
            if (to > from && it != c.end() && *it <= to) cut = *it;
            if (to < from && it != c.begin() && *(it - 1) >= to) cut = *(it - 1);
            (flat ? b.rx() : b.ry()) = cut;
            if (dark(b, pb)) return b;
        }
        double lo = 0, hi = 1;
        for (int k = 0; k < 6; ++k) {
            const double m = (lo + hi) / 2;
            (dark(a + (b - a) * m, float(pa + (pb - pa) * m)) ? lo : hi) = m;
        }
        return a + (b - a) * ((lo + hi) / 2);
    }

    void cell(int i, int j) {
        const int x[4] = {i, i + 1, i + 1, i}, y[4] = {j, j, j + 1, j + 1};
        bool v[4];
        for (int k = 0; k < 4; ++k) v[k] = on(x[k], y[k]);
        const auto key = [&](int k) {                     // edge from corner k to k + 1
            const int cx = k == 1 ? i + 1 : i, cy = k == 2 ? j + 1 : j;
            return quint64(cy) << 33 | quint64(cx) << 1 | quint64(k & 1);
        };
        // Go around the cell. The border comes in where the corners turn dark and leaves where they turn
        // light again; opposite dark corners stay separate.
        for (int k = 0; k < 4; ++k) {
            const int e = (k + 1) % 4;
            if (!v[k] || v[e]) continue;                  // edge k: from dark to light
            int in = (k + 3) % 4;
            while (v[in]) in = (in + 3) % 4;              // edge in: from light to dark
            m_links[key(k)] = {key(in), border(x[k], y[k], x[e], y[e]), false};
        }
    }

    double m_h, m_x, m_y;
    QPointF m_shift;
    int m_cols = 0, m_lines = 0;
    std::vector<std::vector<double>> m_across, m_down;    // crossings of the outline with rows and columns
    std::vector<Row> m_rows;
    std::vector<float> m_pressure;
    std::vector<char> m_on;
    std::unordered_map<quint64, Link> m_links;
    mutable size_t m_found = 0;
};

qsizetype total(const Paths64& p) { qsizetype n = 0; for (const auto& r : p) n += qsizetype(r.size()); return n; }

}  // namespace

QVector<QPolygonF> Geometry::grainOutline(const Object& o, qsizetype maxPoints) const {
    const auto *stroke = o.as<StrokeData>();
    const auto *shape = o.as<ShapeData>();
    const auto *fragment = o.as<FragmentData>();
    const auto rings = outline(o, 0.05);
    const Texture texture = stroke ? stroke->texture : shape ? shape->texture : fragment ? fragment->texture : Texture::Pen;
    if (rings.isEmpty() || texture != Texture::Pencil) return rings;
    maxPoints = std::max<qsizetype>(maxPoints, 16);

    QRectF box = rings[0].boundingRect();
    double area = 0, around = 0;
    Paths64 plain;
    for (const auto& r : rings) {
        box = box.united(r.boundingRect());
        plain.push_back(toPath(r));
        area += unitArea(plain.back());
        for (qsizetype i = 0, n = r.size(), j = n - 1; i < n; j = i++) around += std::hypot(r[i].x() - r[j].x(), r[i].y() - r[j].y());
    }
    area = std::abs(area);
    if (area <= 0) return rings;

    const double width = 2 * area / around;
    const double coarsest = std::max(tuning::GrainGrid, width / 2);
    double h = tuning::GrainGrid;                // first guess, from measured numbers of points per area
    for (int i = 0; i < 4; ++i)
        h = std::max(tuning::GrainGrid, std::sqrt(area * std::min(0.75, 0.23 + 0.25 * std::log(h / 0.25 + 1e-9)) / double(maxPoints)) * 0.95);
    const auto result = [](const Paths64& p) { QVector<QPolygonF> v; v.reserve(qsizetype(p.size())); for (const auto& r : p) v << toRing(r); return v; };
    while (h <= coarsest) {
        Tracer t(rings, box, h, stroke ? stroke->grainOffset : fragment ? fragment->grainOffset : QPointF(), fragment ? fragment->grainPressure : 0.5f);
        if (stroke) t.setPressure(ribbon(*stroke, 0.1));
        Paths64 found;
        for (const auto& p : t.trace()) {
            Path64 q = Clipper2Lib::SimplifyPath(p, h * 0.1 * Units);
            if (q.size() > 2 && std::abs(unitArea(q)) > h * h * 0.1) found.push_back(std::move(q));
        }
        const qsizetype n = total(found);
        if (n <= maxPoints) return result(found);
        h *= std::clamp(std::sqrt(double(n) / double(maxPoints)), 1.15, 3.0);
    }
    // No room for grain: the plain outline, simplified as far as necessary.
    for (double e = 0.02; total(plain) > maxPoints && e < 1e6; e *= 2) {
        Paths64 q;
        for (const auto& p : plain) { Path64 r = Clipper2Lib::SimplifyPath(p, e * Units); if (r.size() > 2) q.push_back(std::move(r)); }
        if (q.empty()) break;
        plain = std::move(q);
    }
    return result(plain);
}

}  // namespace wb::ink
