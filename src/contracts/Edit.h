// Implemented by module "edit" (P06), which also keeps the selection frame on the canvas current.
#pragma once
#include "Tools.h"

namespace wb {

class IEditActions {           // all act on the selection, one undo step each
public:
    virtual ~IEditActions() = default;
    virtual void setContext(ToolContext*) = 0;   // nullptr when the board closes
    virtual void copy() = 0;
    virtual void cut() = 0;
    virtual void paste(std::optional<QPointF> at) = 0;  // board; none = middle of the view
    virtual void duplicate() = 0;
    virtual void deleteSelected() = 0;
    virtual void selectAll() = 0;
    virtual void recolor(QRgb) = 0;
    virtual void setNoteFill(QRgb) = 0;
    virtual void setLineStyle(LineStyle) = 0;    // of shapes, lines and arrows
    virtual void toFront() = 0;
    virtual void toBack() = 0;
    virtual void rotateBy(double degrees) = 0;   // around a point that stays the same while the selection is only rotated
    virtual void nudge(QPointF delta) = 0;
    virtual void resizeBy(double factor) = 0;
    virtual bool holds(QPointF screen) const = 0;   // a press here takes hold of the selection: a handle, or inside its frame
};

}  // namespace wb
