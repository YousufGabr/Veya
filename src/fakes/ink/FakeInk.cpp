// Stand-in: unfiltered ink whose width follows the pressure a little; erasing removes whole objects.
#include "Services.h"
#include <QLineF>
#include <QPainterPath>
#include <algorithm>
#include <clipper2/clipper.h>
#include <cmath>

namespace wb {
namespace {

double width(Texture t, double pressure) {
    if (t == Texture::Highlighter) return 1;
    const double lo = 0.6, hi = maxWidthFactor(t);
    return pressure < 0.5 ? lo + (1 - lo) * pressure * 2 : 1 + (hi - 1) * (pressure - 0.5) * 2;
}

double distance(QPointF p, QPointF a, QPointF b) {
    const QPointF d = b - a;
    const double l = QPointF::dotProduct(d, d);
    const double t = l > 0 ? std::clamp(QPointF::dotProduct(p - a, d) / l, 0.0, 1.0) : 0;
    const QPointF q = p - (a + d * t);
    return std::hypot(q.x(), q.y());
}

class Builder final : public IStrokeBuilder {
public:
    void begin(const PenProfile& p, double) override {
        m_live = {};
        m_live.stroke = {p.texture, p.color, p.thickness, {}};
    }
    void add(const RawSample& s) override {
        auto& pts = m_live.stroke.points;
        if (pts.isEmpty()) m_live.origin = s.pos;
        const QPointF p = s.pos - m_live.origin;
        if (!pts.isEmpty() && std::hypot(pts.last().x - p.x(), pts.last().y - p.y()) < 0.3) return;
        pts << InkPoint{float(p.x()), float(p.y()), s.hasPressure ? float(std::clamp(s.pressure, 0.0, 1.0)) : 0.5f};
        m_live.stablePoints = int(pts.size());
    }
    const LiveInk& live() const override { return m_live; }
    ObjectPtr finish() override {
        if (m_live.stroke.points.isEmpty()) return nullptr;
        Object o;
        o.origin = m_live.origin;
        o.data = m_live.stroke;
        m_live = {};
        return recentred(std::move(o));
    }
    void cancel() override { m_live = {}; }
private:
    LiveInk m_live;
};

class Geometry final : public IInkGeometry {
public:
    Ribbon ribbon(const StrokeData& s, double) const override {
        Ribbon r;
        r.roundCaps = s.texture != Texture::Highlighter;
        const auto n = s.points.size();
        for (qsizetype i = 0; i < n; ++i) {
            const auto &a = s.points[std::max<qsizetype>(0, i - 1)], &b = s.points[std::min(n - 1, i + 1)];
            QVector2D d(b.x - a.x, b.y - a.y);
            d = d.isNull() ? QVector2D(1, 0) : d.normalized();
            const auto& p = s.points[i];
            r.points << RibbonPoint{{p.x, p.y}, {-d.y(), d.x()}, float(s.thickness * width(s.texture, p.pressure) / 2), p.pressure};
        }
        return r;
    }
    QVector<QPolygonF> outline(const Object& o, double) const override {
        if (const auto* f = o.as<FragmentData>()) return f->rings;
        Clipper2Lib::PathsD parts;
        const auto add = [&](const QPolygonF& r) {
            Clipper2Lib::PathD p;
            for (const auto& v : r) p.emplace_back(v.x(), v.y());
            if (Clipper2Lib::Area(p) < 0) std::reverse(p.begin(), p.end());
            parts.push_back(std::move(p));
        };
        const auto circle = [&](QPointF c, double r) {
            QPolygonF q;
            for (int k = 0; k < 24; ++k) q << c + QPointF(std::cos(k * M_PI / 12), std::sin(k * M_PI / 12)) * r;
            add(q);
        };
        if (const auto* s = o.as<StrokeData>()) {
            const Ribbon r = ribbon(*s, 0.1);
            const auto side = [](const RibbonPoint& x, float f) { return x.center + (x.normal * x.halfWidth * f).toPointF(); };
            for (qsizetype i = 0; i < r.points.size(); ++i) {
                const auto& p = r.points[i];
                if (r.roundCaps || r.points.size() == 1 || (i > 0 && i + 1 < r.points.size())) circle(p.center, p.halfWidth);
                if (i > 0) add({side(r.points[i - 1], 1), side(p, 1), side(p, -1), side(r.points[i - 1], -1)});
            }
        } else if (const auto* h = o.as<ShapeData>()) {
            QPolygonF line(h->vertices);
            if (h->kind == ShapeKind::Ellipse) {
                line.clear();
                for (int k = 0; k < 96; ++k) line << QPointF(h->vertices[0].x() * std::cos(k * M_PI / 48), h->vertices[0].y() * std::sin(k * M_PI / 48));
            }
            const double w = h->thickness / 2;
            const qsizetype n = line.size(), segments = h->kind == ShapeKind::Line ? n - 1 : n;
            for (qsizetype i = 0; i < segments; ++i) {
                const QPointF a = line[i], b = line[(i + 1) % n];
                const double l = std::hypot(b.x() - a.x(), b.y() - a.y());
                if (l <= 0) continue;
                const QPointF d = (b - a) / l * w, m(-d.y(), d.x());
                add({a - d + m, b + d + m, b + d - m, a - d - m});   // square ends give sharp corners
            }
            for (const auto& head : arrowHeads(*h)) add(head);
        }
        QVector<QPolygonF> out;
        for (const auto& p : Clipper2Lib::Union(parts, Clipper2Lib::FillRule::NonZero, 3)) {
            QPolygonF q;
            for (const auto& v : p) q << QPointF(v.x, v.y);
            out << q;
        }
        return out;
    }
    QVector<QPolygonF> grainOutline(const Object& o, qsizetype) const override { return outline(o, 0.25); }
    bool hit(const Object& o, QPointF world, double tolerance) const override {
        if (!isInk(o.type())) return false;
        const QPointF p = worldTransform(o).inverted().map(world);
        if (const auto* s = o.as<StrokeData>()) {
            for (qsizetype i = 0; i < s->points.size(); ++i) {
                const auto &a = s->points[std::max<qsizetype>(0, i - 1)], &b = s->points[i];
                if (distance(p, {a.x, a.y}, {b.x, b.y}) <= s->thickness * width(s->texture, b.pressure) / 2 + tolerance) return true;
            }
            return false;
        }
        const auto rings = outline(o, 0.25);
        QPainterPath path;
        for (const auto& r : rings) {
            path.addPolygon(r); path.closeSubpath();
            for (qsizetype i = 0; i < r.size(); ++i) if (distance(p, r[i], r[(i + 1) % r.size()]) <= tolerance) return true;
        }
        return path.contains(p);
    }
    std::optional<QVector<ObjectPtr>> erase(const ObjectPtr& o, const QVector<QPointF>& path, double radius) const override {
        if (!isInk(o->type())) return {};
        for (qsizetype i = 0; i < path.size(); ++i) {
            const QPointF a = path[std::max<qsizetype>(0, i - 1)], b = path[i];
            const int steps = 1 + int(QLineF(a, b).length() / std::max(1.0, radius / 2));
            for (int k = 0; k <= steps; ++k) if (hit(*o, a + (b - a) * (double(k) / steps), radius)) return QVector<ObjectPtr>{};
        }
        return {};
    }
};

}  // namespace

void installInk(Services& s) {
    s.ink = s.make<Geometry>();
    s.newStroke = [] { return std::make_unique<Builder>(); };
}
}  // namespace wb
