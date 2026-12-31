// A smooth stroke along a curve, pointed at both ends, with colors that run along it. Drawn by the graphics card.
#pragma once
#include <QColor>
#include <QPolygonF>
#include <QQuickItem>
#include <QVariantList>

namespace wb {
class FlowLine : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(QVariantList curve READ curve WRITE setCurve NOTIFY curveChanged)   // x, y of the start, then of two handles and an end for each piece
    Q_PROPERTY(QVariantList colors READ colors WRITE setColors NOTIFY changed)     // spread evenly over the whole curve
    Q_PROPERTY(double from READ from WRITE setFrom NOTIFY changed)                 // the drawn part, 0 to 1 of the length
    Q_PROPERTY(double to READ to WRITE setTo NOTIFY changed)
    Q_PROPERTY(double thickness READ thickness WRITE setThickness NOTIFY changed)
    Q_PROPERTY(double tail READ tail WRITE setTail NOTIFY changed)                 // length over which it gets thinner
    Q_PROPERTY(double head READ head WRITE setHead NOTIFY changed)
    Q_PROPERTY(double past READ past WRITE setPast NOTIFY changed)                 // how far the point has gone on beyond the end of the curve
    Q_PROPERTY(double length READ length NOTIFY curveChanged)
public:
    explicit FlowLine(QQuickItem* parent = nullptr) : QQuickItem(parent) { setFlag(ItemHasContents); }
    QVariantList curve() const { return m_curve; }
    void setCurve(const QVariantList&);
    QVariantList colors() const { return m_colorList; }
    void setColors(const QVariantList&);
    double from() const { return m_from; }
    void setFrom(double v) { set(m_from, v); }
    double to() const { return m_to; }
    void setTo(double v) { set(m_to, v); }
    double thickness() const { return m_thickness; }
    void setThickness(double v) { set(m_thickness, v); }
    double tail() const { return m_tail; }
    void setTail(double v) { set(m_tail, v); }
    double head() const { return m_head; }
    void setHead(double v) { set(m_head, v); }
    double past() const { return m_past; }
    void setPast(double v) { set(m_past, v); }
    double length() const { return m_lengths.isEmpty() ? 0 : m_lengths.last(); }
    Q_INVOKABLE QPointF pointAt(double part) const;
signals:
    void curveChanged();
    void changed();
private:
    QSGNode* updatePaintNode(QSGNode*, UpdatePaintNodeData*) override;
    void set(double& to, double v) { if (to == v) return; to = v; emit changed(); update(); }
    QPointF at(double distance) const;
    QColor colorAt(double part) const;
    QVariantList m_curve, m_colorList;
    QVector<QColor> m_colors;
    QPolygonF m_points;
    QVector<double> m_lengths;              // from the start to each point
    double m_from = 0, m_to = 1, m_thickness = 4, m_tail = 60, m_head = 20, m_past = 0;
};
}  // namespace wb
