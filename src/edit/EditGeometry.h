// Calculations for selecting and resizing. No state, no canvas changes.
#pragma once
#include "Services.h"

namespace wb::edit {

inline constexpr double HitTolerancePx = 6;
inline constexpr double MaxObjectSize = 1e6;   // files refuse objects above 1e7

struct Handle {
    int x = 0, y = 0;          // -1, 0 or 1: which side of the frame. Both 0: the rotation handle
    bool rotates() const { return x == 0 && y == 0; }
};

QPointF turned(QPointF, double degrees);
QRectF coreBounds(const Object&);              // local, without line thickness and arrow heads
SelectionFrame boxOf(const QVector<ObjectPtr>&);     // not for an empty list
SelectionFrame frameOf(const QVector<ObjectPtr>&);   // the same, but a single line gets its own kind of frame
bool isLine(const Object&);
std::pair<QPointF, QPointF> lineEnds(const Object&);            // of a line, on the board
ObjectPtr withEnds(const ObjectPtr& line, QPointF from, QPointF to);
std::optional<Handle> handleAt(const SelectionFrame&, const ICanvas&, QPointF screen);
QPointF inFrameAxes(const SelectionFrame&, QPointF board);   // relative to the frame's centre
bool contains(const SelectionFrame&, QPointF board);
bool touches(const Object&, const IInkGeometry&, QPointF board, double tolerance);
ObjectPtr topmost(const Document&, const IInkGeometry&, QPointF board, double tolerance);
double shareInside(const Object&, const QRectF& board);      // 0 to 1
double shareInside(const Object&, const QPolygonF& board);

// Resizes objects together so that the frame around them follows the pointer exactly, although line
// thickness may grow, stay the same, or do both within one selection.
class Resizer {
public:
    struct Out { QVector<ObjectPtr> objects; SelectionFrame frame; };
    Resizer(QVector<ObjectPtr>, SelectionFrame, ThicknessPolicy, const ITextLayout*);
    // handle: where the dragged handle should be, in the frame's axes relative to its original centre.
    Out drag(Handle, QPointF handle, bool shift) const;
    Out by(double factor) const;               // around the centre
private:
    struct Item {
        ObjectPtr object;
        QPointF centre;                        // origin in the frame's axes, relative to its centre
        double lo[2], hi[2];                   // geometry relative to centre, per axis
        double least[2];                       // smallest scale along the object's own axes
        double marginLo[2], marginHi[2];       // what line thickness and arrow heads add
        bool thick, square;                    // thickness is scaled; always square (emoji)
    };
    double extent(int axis, double sx, double sy) const;
    double least(int axis) const;              // smallest allowed scale
    double solve(int axis, double target, bool uniform, double other) const;
    ObjectPtr scaled(const Item&, double sx, double sy, bool uniform) const;
    Out apply(double sx, double sy, bool uniform, QPointF anchor) const;   // anchor: 0 to 1 on both axes
    QVector<Item> m_items;
    SelectionFrame m_frame;
    ThicknessPolicy m_policy;
    const ITextLayout* m_text;
    bool m_heads = false;                      // there are arrows
    bool m_flat[2] = {false, false};           // e.g. a horizontal line has no height to scale
};

}  // namespace wb::edit
