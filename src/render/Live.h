// The stroke being drawn. Finished parts become meshes that are never touched again,
// so the work for each event does not depend on the length of the stroke.
#pragma once
#include "Mesh.h"

namespace wb::render {
class LiveStroke {
public:
    explicit LiveStroke(std::shared_ptr<Graveyard> g) : m_grave(std::move(g)) {}
    bool accepts(const LiveInk&) const;             // a continuation of the same stroke
    void update(const LiveInk&);
    void refresh(const IInkGeometry&, double tolerance);   // builds what is new. Once per frame
    void lost();                                    // graphics memory is gone: build everything again
    bool matches(const Object&) const;              // the object made from this stroke
    QPointF origin() const { return m_origin; }
    Texture texture() const { return m_style.texture; }
    const std::vector<MeshPtr>& pieces() const { return m_pieces; }
    const MeshPtr& tail() const { return m_tail; }
private:
    std::shared_ptr<Graveyard> m_grave;
    QPointF m_origin;
    StrokeData m_style;                             // without points
    QVector<InkPoint> m_points;
    int m_stable = 0, m_sealed = 0;
    bool m_dirty = false;
    std::vector<MeshPtr> m_pieces;
    MeshPtr m_tail;
};
}  // namespace wb::render
