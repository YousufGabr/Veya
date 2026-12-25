// Implemented by module "render" (P04).
#pragma once
#include "Ink.h"
#include <QImage>
#include <QSet>
#include <functional>

class QQuickItem;

namespace wb {
class IBoardSession;

struct SelectionFrame {
    QPointF center;            // board
    QSizeF size;               // board units, unrotated
    double rotation = 0;
    bool handles = true;
    QString badge;             // short text beside the frame, e.g. "45 deg"
    bool line = false;         // a single line or arrow: size = (length, thickness), handles only at its two ends and for rotating
};
struct EraserCircle {
    QPointF screen;
    double radiusPx = 12;
};

// Fixed handle geometry in screen pixels, so that tools can test for clicks.
inline constexpr double HandleSizePx = 10, HandleClickPx = 20, RotateHandleOffsetPx = 28;

// The QML type is WhiteboardCanvas in module Whiteboard.Canvas: a QQuickItem that is also an ICanvas
// (dynamic_cast<ICanvas*>(item)). It has the read-only QML property "zoom" and the signal "viewChanged()".
// "screen" means pixels relative to the canvas item.
class ICanvas {
public:
    virtual ~ICanvas() = default;
    virtual QQuickItem* item() = 0;
    virtual void setSession(IBoardSession*) = 0;        // nullptr before the session closes
    virtual Viewport view() const = 0;
    virtual void setView(Viewport, bool animate) = 0;
    virtual void zoomAt(QPointF screen, double factor) = 0;
    virtual void fitContent(bool animate) = 0;
    virtual QPointF toBoard(QPointF screen) const = 0;
    virtual QPointF toScreen(QPointF board) const = 0;
    virtual void setLive(const LiveInk*) = 0;           // copied; nullptr clears
    virtual void setPreview(const QVector<ObjectPtr>&) = 0;  // shown instead of the same ids; empty clears
    virtual void lift(const QSet<ObjectId>&, const QTransform&) = 0;  // extra board transform
    virtual void drop() = 0;
    virtual void setHidden(const QSet<ObjectId>&) = 0;  // e.g. text being edited
    virtual void setFaded(const QSet<ObjectId>&) = 0;   // about to be erased
    virtual void setSelectionFrame(const std::optional<SelectionFrame>&) = 0;
    virtual void setMarquee(const std::optional<QRectF>&) = 0;          // board
    virtual void setLasso(const QPolygonF&) = 0;        // board; closed by the canvas. Empty clears
    virtual void setEraserCircle(const std::optional<EraserCircle>&) = 0;
    virtual void requestThumbnail(QSize max, std::function<void(QImage)>) = 0;  // answers on the main thread
};

}  // namespace wb
