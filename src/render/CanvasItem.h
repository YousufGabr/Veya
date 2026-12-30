// The canvas: keeps the picture of the board current and hands it to the render thread.
//
// "Wanted" is what the document and the tools ask for right now. "Shown" is what is drawn. While meshes for a change
// are built on worker threads, the old state stays visible as a whole, and then everything changes in one frame.
#pragma once
#include "Live.h"
#include "Nodes.h"
#include "Scene.h"
#include <QQuickItem>
#include <QVariantAnimation>

namespace wb {
class Canvas : public QQuickItem, public ICanvas {      // not final: QQmlElement inherits from it
    Q_OBJECT
    Q_PROPERTY(double zoom READ zoom NOTIFY viewChanged)
public:
    explicit Canvas(QQuickItem* parent = nullptr);
    ~Canvas() override;
    static Services* services;
    double zoom() const { return m_view.zoom; }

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
    void setLasso(const QPolygonF&) override;
    void setEraserCircle(const std::optional<EraserCircle>&) override;
    // The answer never comes if the board is closed first.
    void requestThumbnail(QSize max, std::function<void(QImage)>) override;

    bool settled() const;                               // for tests: nothing is being built
    qint64 meshBytes() const;
signals:
    void viewChanged();
protected:
    void updatePolish() override;
    QSGNode* updatePaintNode(QSGNode*, UpdatePaintNodeData*) override;
    void geometryChange(const QRectF&, const QRectF&) override;
    void itemChange(ItemChange, const ItemChangeData&) override;
private:
    struct Changes {                                    // temporary changes made by tools
        quint64 serial = 0;
        QVector<ObjectPtr> previewOrder;                // by z, then those without z, which belong on top
        QHash<ObjectId, QPair<render::SlotPtr, int>> preview;
        render::Slots previewSlots;
        QSet<ObjectId> hidden, faded;
        QHash<ObjectId, QTransform> lifted;
        bool none() const { return preview.isEmpty() && lifted.isEmpty() && hidden.isEmpty() && faded.isEmpty(); }
    };
    struct State { render::Slots slots_; quint64 serial = 0; Changes changes; };
    struct Ghost { std::shared_ptr<render::LiveStroke> live; quint64 until; };   // finished, but not yet part of "shown"

    void refresh();
    void applyView(Viewport);
    void stopAnimation();
    void documentChanged(const Command&);
    void loadAll();
    void takeOver(const State&);
    void start(std::vector<render::Task>, bool commit);
    double scale() const;                               // device pixels per board unit
    QRectF seen(double margin = 0) const;
    QTransform boardToItem() const;
    QRectF boundsOf(const render::Slot&, const Changes&) const;
    void limitMemory();
    void rebuildPreviewSlots();
    void rebuildLifted();
    void compose(const QRectF& seen, int lod);
    void composeOverlay(render::Frame&);
    void forgetUploads();

    IBoardSession* m_session = nullptr;
    Viewport m_view;
    QVariantAnimation* m_animation = nullptr;
    std::shared_ptr<render::Graveyard> m_grave = std::make_shared<render::Graveyard>();
    State m_wanted, m_shown, m_target;                  // m_target: what the running commit job leads to
    quint64 m_generation = 0, m_round = 0, m_lastChange = 0;
    bool m_committing = false, m_filling = false;
    std::shared_ptr<render::LiveStroke> m_live;
    QHash<QString, std::shared_ptr<render::LiveStroke>> m_remoteLives;
    QVector<ObjectPtr> m_localPreviewObjs;
    QHash<QString, QVector<ObjectPtr>> m_remotePreviewObjs;
    QSet<ObjectId> m_localLiftIds;
    QTransform m_localLift;
    QHash<QString, QPair<QSet<ObjectId>, QTransform>> m_remoteLifts;
    bool m_liveEnded = false;
    std::vector<Ghost> m_ghosts;
    render::Pictures m_pictures{m_grave};
    std::optional<SelectionFrame> m_frame;
    std::optional<QRectF> m_marquee;
    QPolygonF m_lasso;
    std::optional<EraserCircle> m_eraser;
    render::MeshPtr m_frameMesh, m_marqueeMesh, m_lassoMesh, m_eraserMesh, m_badgeMesh;
    double m_frameZoom = 0;
    std::shared_ptr<QTextDocument> m_badge;
    quint64 m_badgeKey = 0;
    QSet<quint64> m_textKeys;                           // text nodes that exist
    std::optional<render::Frame> m_next;                // for the render thread
    std::shared_ptr<std::atomic<bool>> m_cancelThumbnails = std::make_shared<std::atomic<bool>>(false);
    QThreadPool m_pool, m_thumbnailPool;                // last, so that they end first
};
}  // namespace wb
