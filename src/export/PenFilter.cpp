#include "PenFilter.h"
#include <QPaintEngine>
#include <QPainterPath>

namespace wb::exporting {
namespace {

class Engine final : public QPaintEngine {
public:
    explicit Engine(QPainter& t) : QPaintEngine(AllFeatures), m_target(t) {}
    bool begin(QPaintDevice*) override { return true; }
    bool end() override { return true; }
    Type type() const override { return User; }

    void updateState(const QPaintEngineState& s) override {
        const auto dirty = s.state();
        if (dirty & DirtyTransform) m_target.setTransform(s.transform());
        if (dirty & DirtyPen) {
            const QPen pen = s.pen();
            if (pen.style() == Qt::NoPen || pen.brush().style() == Qt::NoBrush) m_target.setPen(Qt::NoPen); else m_target.setPen(pen);
        }
        if (dirty & DirtyBrush) m_target.setBrush(s.brush());
        if (dirty & DirtyBrushOrigin) m_target.setBrushOrigin(s.brushOrigin());
        if (dirty & DirtyFont) m_target.setFont(s.font());
        if (dirty & DirtyOpacity) m_target.setOpacity(s.opacity());
        if (dirty & DirtyCompositionMode) m_target.setCompositionMode(s.compositionMode());
        if (dirty & DirtyBackground) m_target.setBackground(s.backgroundBrush());
        if (dirty & DirtyBackgroundMode) m_target.setBackgroundMode(s.backgroundMode());
        if (dirty & DirtyHints) {
            m_target.setRenderHints(m_target.renderHints(), false);
            m_target.setRenderHints(s.renderHints());
        }
        if (dirty & DirtyClipRegion) m_target.setClipRegion(s.clipRegion(), s.clipOperation());
        if (dirty & DirtyClipPath) m_target.setClipPath(s.clipPath(), s.clipOperation());
        if (dirty & DirtyClipEnabled) m_target.setClipping(s.isClipEnabled());
    }
    void drawPath(const QPainterPath& p) override { m_target.drawPath(p); }
    void drawPolygon(const QPointF* p, int n, PolygonDrawMode mode) override {
        if (mode == PolylineMode) m_target.drawPolyline(p, n);
        else m_target.drawPolygon(p, n, mode == WindingMode ? Qt::WindingFill : Qt::OddEvenFill);
    }
    void drawPixmap(const QRectF& r, const QPixmap& p, const QRectF& from) override { m_target.drawPixmap(r, p, from); }
    void drawImage(const QRectF& r, const QImage& i, const QRectF& from, Qt::ImageConversionFlags f) override { m_target.drawImage(r, i, from, f); }
    void drawTiledPixmap(const QRectF& r, const QPixmap& p, const QPointF& at) override { m_target.drawTiledPixmap(r, p, at); }
    void drawTextItem(const QPointF& at, const QTextItem& t) override { if (painter()->pen().color().alpha()) m_target.drawTextItem(at, t); }

private:
    QPainter& m_target;
};

class Device final : public QPaintDevice {
public:
    explicit Device(QPainter& t) : m_target(t), m_engine(t) {}
    QPaintEngine* paintEngine() const override { return &m_engine; }
protected:
    int metric(PaintDeviceMetric m) const override {
        const QPaintDevice& d = *m_target.device();
        switch (m) {
        case PdmWidth: return d.width();
        case PdmHeight: return d.height();
        case PdmWidthMM: return d.widthMM();
        case PdmHeightMM: return d.heightMM();
        case PdmNumColors: return d.colorCount();
        case PdmDepth: return d.depth();
        case PdmDpiX: return d.logicalDpiX();
        case PdmDpiY: return d.logicalDpiY();
        case PdmPhysicalDpiX: return d.physicalDpiX();
        case PdmPhysicalDpiY: return d.physicalDpiY();
        case PdmDevicePixelRatio: return 1;
        case PdmDevicePixelRatioScaled: return int(devicePixelRatioFScale());
        default: return QPaintDevice::metric(m);
        }
    }
private:
    QPainter& m_target;
    mutable Engine m_engine;
};

}  // namespace

void withoutEmptyPens(QPainter& target, const std::function<void(QPainter&)>& draw) {
    target.save();
    {
        Device device(target);
        QPainter p(&device);
        p.setRenderHints(target.renderHints());
        p.setTransform(target.transform());
        draw(p);
    }
    target.restore();
}

}  // namespace wb::exporting
