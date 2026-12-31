#include "FlowLine.h"
#include <QQuickWindow>
#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>
#include <algorithm>
#include <cmath>

namespace wb {
void FlowLine::setCurve(const QVariantList& c) {
    if (c == m_curve) return;
    m_curve = c;
    m_points.clear();
    m_lengths.clear();
    const auto p = [&](qsizetype i) { return QPointF(c.value(2 * i).toDouble(), c.value(2 * i + 1).toDouble()); };
    const auto add = [&](QPointF q) {
        const QPointF d = m_points.isEmpty() ? QPointF() : q - m_points.last();
        m_lengths << (m_lengths.isEmpty() ? 0 : m_lengths.last() + std::hypot(d.x(), d.y()));
        m_points << q;
    };
    if (c.size() >= 2) add(p(0));
    for (qsizetype i = 1; 2 * (i + 2) + 1 < c.size(); i += 3) {
        const QPointF a = p(i - 1), b = p(i), f = p(i + 1), e = p(i + 2);
        constexpr int N = 64;
        for (int k = 1; k <= N; ++k) {
            const double t = double(k) / N, u = 1 - t;
            add(u * u * u * a + 3 * u * u * t * b + 3 * u * t * t * f + t * t * t * e);
        }
    }
    emit curveChanged();
    update();
}

void FlowLine::setColors(const QVariantList& l) {
    if (l == m_colorList) return;
    m_colorList = l;
    m_colors.clear();
    for (const QVariant& v : l) m_colors << v.value<QColor>();
    emit changed();
    update();
}

QPointF FlowLine::at(double distance) const {
    if (m_points.isEmpty()) return {};
    const auto it = std::lower_bound(m_lengths.begin(), m_lengths.end(), distance);
    if (it == m_lengths.begin()) return m_points.first();
    if (it == m_lengths.end()) return m_points.last();
    const qsizetype i = it - m_lengths.begin();
    const double step = m_lengths[i] - m_lengths[i - 1];
    return m_points[i - 1] + (m_points[i] - m_points[i - 1]) * (step > 0 ? (distance - m_lengths[i - 1]) / step : 0);
}
QPointF FlowLine::pointAt(double part) const { return at(part * length()); }

QColor FlowLine::colorAt(double part) const {
    if (m_colors.isEmpty()) return Qt::black;
    const double x = std::clamp(part, 0.0, 1.0) * double(m_colors.size() - 1);
    const qsizetype i = std::min(qsizetype(x), std::max<qsizetype>(0, m_colors.size() - 2));
    const QColor a = m_colors[i], b = m_colors.value(i + 1, a);
    const float f = float(x - double(i));
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * f, a.greenF() + (b.greenF() - a.greenF()) * f,
                            a.blueF() + (b.blueF() - a.blueF()) * f, a.alphaF() + (b.alphaF() - a.alphaF()) * f);
}

QSGNode* FlowLine::updatePaintNode(QSGNode* old, UpdatePaintNodeData*) {
    const double all = length(), a = std::clamp(m_from, 0.0, 1.0) * all, b = std::clamp(m_to, 0.0, 1.0) * all;
    if (b - a < 0.5 || m_points.size() < 2) { delete old; return nullptr; }
    auto* node = static_cast<QSGGeometryNode*>(old);
    const int steps = std::clamp(int((b - a) / 5), 8, 600);
    const int vertices = (steps + 1) * 4, indexes = steps * 18;
    if (!node) {
        node = new QSGGeometryNode;
        auto* g = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), vertices, indexes);
        g->setDrawingMode(QSGGeometry::DrawTriangles);
        node->setGeometry(g);
        auto* m = new QSGVertexColorMaterial;
        m->setFlag(QSGMaterial::Blending);
        node->setMaterial(m);
        node->setFlags(QSGNode::OwnsGeometry | QSGNode::OwnsMaterial);
    } else if (node->geometry()->vertexCount() != vertices) {
        node->geometry()->allocate(vertices, indexes);
    }
    // Across: a clear edge, two inner points, a clear edge. The outer ones make it smooth without multisampling.
    const double feather = 1.0 / (window() ? window()->effectiveDevicePixelRatio() : 1.0);
    auto* v = node->geometry()->vertexDataAsColoredPoint2D();
    quint16* index = node->geometry()->indexDataAsUShort();
    for (int i = 0; i <= steps; ++i) {
        const double s = a + (b - a) * i / steps;
        const QPointF p = at(s), along = at(std::min(all, s + 1.5)) - at(std::max(0.0, s - 1.5));
        const double l = std::max(1e-6, std::hypot(along.x(), along.y()));
        const QPointF n(-along.y() / l, along.x() / l);
        // Pointed, and without a corner where the full width is reached; reveal.frag does the same.
        const auto taper = [](double x, double over) { const double t = over <= 0 ? 1 : std::clamp(x / over, 0.0, 1.0); return t * (2 - t); };
        const double half = m_thickness / 2 * taper(s - a, m_tail) * taper(b + m_past - s, m_head);
        const QColor c = colorAt(all > 0 ? s / all : 0);
        const float strength = float(std::min(1.0, half / feather + 0.15)) * c.alphaF();
        const auto byte = [&](float x) { return uchar(std::lround(x * strength * 255)); };
        const double inner = std::max(0.0, half - feather / 2), outer = half + feather / 2;
        const double across[4]{-outer, -inner, inner, outer};
        for (int k = 0; k < 4; ++k) {
            const QPointF q = p + n * across[k];
            const bool in = k == 1 || k == 2;
            v[i * 4 + k].set(float(q.x()), float(q.y()), in ? byte(c.redF()) : uchar(0), in ? byte(c.greenF()) : uchar(0),
                             in ? byte(c.blueF()) : uchar(0), in ? byte(1) : uchar(0));
        }
        if (i == steps) break;
        for (int k = 0; k < 3; ++k) {
            const quint16 o = quint16(i * 4 + k);
            for (const int add : {0, 1, 4, 1, 5, 4}) *index++ = quint16(o + add);
        }
    }
    node->markDirty(QSGNode::DirtyGeometry);
    return node;
}
}  // namespace wb
