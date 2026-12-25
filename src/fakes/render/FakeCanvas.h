#pragma once
#include "Services.h"
#include <QQuickPaintedItem>

namespace wb {
class FakeCanvas : public QQuickPaintedItem, public ICanvas {
    Q_OBJECT
    Q_PROPERTY(double zoom READ zoom NOTIFY viewChanged)
public:
    explicit FakeCanvas(QQuickItem* parent = nullptr);
    static Services* services;
    double zoom() const { return m_view.zoom; }
    void paint(QPainter*) override;

    QQuickItem* item() override { return this; }
    void setSession(IBoardSession*) override;
    Viewport view() const override { return m_view; }
    void setView(Viewport, bool animate) override;
    void zoomAt(QPointF screen, double factor) override;
    void fitContent(bool animate) override;
    QPointF toBoard(QPointF) const override;
    QPointF toScreen(QPointF) const override;
    void setLive(const LiveInk*) override;
    void setPreview(const QVector<ObjectPtr>&) override;
    void lift(const QSet<ObjectId>&, const QTransform&) override;
    void drop() override;
    void setHidden(const QSet<ObjectId>&) override;
    void setFaded(const QSet<ObjectId>&) override;
    void setSelectionFrame(const std::optional<SelectionFrame>&) override;
    void setMarquee(const std::optional<QRectF>&) override;
    void setLasso(const QPolygonF&) override {}
    void setEraserCircle(const std::optional<EraserCircle>&) override;
    void requestThumbnail(QSize max, std::function<void(QImage)>) override;
signals:
    void viewChanged();
private:
    void draw(QPainter&, const Object&);
    QTransform boardToScreen() const;
    IBoardSession* m_session = nullptr;
    Viewport m_view;
    std::optional<LiveInk> m_live;
    QHash<ObjectId, ObjectPtr> m_preview;
    QSet<ObjectId> m_lifted, m_hidden, m_faded;
    QTransform m_lift;
    std::optional<SelectionFrame> m_frame;
    std::optional<QRectF> m_marquee;
    std::optional<EraserCircle> m_eraser;
};
}  // namespace wb
