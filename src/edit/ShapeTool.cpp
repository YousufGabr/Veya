// Placing shapes and arrows by dragging.
#include "EditTools.h"
#include <algorithm>
#include <cmath>

namespace wb::edit {
namespace {

constexpr double LeastDragPx = 4, SnapDegrees = 15;

class ShapeTool final : public ITool {
public:
    ShapeTool(Actions& a, bool arrow) : m_actions(a), m_select(makeSelectTool(a)), m_arrow(arrow) {}
    ~ShapeTool() override { m_actions.end(this); }

    void event(const PointerEvent& e, ToolContext& c) override {
        if (e.phase == Phase::Cancel) { cancel(c); return; }
        // The shape drawn last is still selected and shows its handles, so they have to work.
        if (e.phase == Phase::Hover || e.phase == Phase::Press)
            m_handle = !m_down && m_actions.editable() && m_actions.frame() && handleAt(*m_actions.frame(), c.canvas, e.screen);
        if (m_handle) {
            m_select->event(e, c);
            if (e.phase == Phase::Release) m_handle = false;
            return;
        }
        if (e.phase == Phase::Press) {
            cancel(c);
            if (c.services.textEditing && c.services.textEditing->active()) c.services.textEditing->commit();
            if (!m_actions.editable() || !m_actions.begin(this)) return;
            m_down = true;
            m_start = e;
            m_id = newId();
        }
        if (!m_down || e.phase == Phase::Hover) return;
        const bool enough = std::hypot(e.screen.x() - m_start.screen.x(), e.screen.y() - m_start.screen.y()) >= LeastDragPx;
        if (e.phase == Phase::Move) {
            c.canvas.setPreview(enough ? QVector<ObjectPtr>{build(e, c)} : QVector<ObjectPtr>());
        } else if (e.phase == Phase::Release) {
            if (enough) {
                m_actions.apply(QCoreApplication::translate("wb::edit::Actions", "Add shape"), {{nullptr, build(e, c)}});
                c.selection.set({m_id});
            }
            cancel(c);
        }
    }
    void cancel(ToolContext& c) override {
        if (std::exchange(m_handle, false)) m_select->cancel(c);
        if (!m_down) return;
        m_down = false;
        c.canvas.setPreview({});
        m_actions.end(this);
    }
    QCursor cursor() const override { return m_handle ? m_select->cursor() : QCursor(Qt::CrossCursor); }

private:
    ObjectPtr build(const PointerEvent& e, const ToolContext& c) const {
        const bool shift = e.modifiers & Qt::ShiftModifier;
        const QString kind = m_arrow ? QStringLiteral("line") : c.options.value(QStringLiteral("shape"), QStringLiteral("rectangle")).toString();
        QPointF to = e.board - m_start.board;
        ShapeData s;
        s.texture = c.pen.texture;
        s.color = c.pen.color;
        s.thickness = c.pen.thickness;
        s.style = LineStyle(std::clamp(c.options.value(QStringLiteral("style")).toInt(), 0, 2));
        if (kind == u"line") {
            if (shift) {
                const double l = std::hypot(to.x(), to.y()), step = qDegreesToRadians(SnapDegrees);
                const double a = std::round(std::atan2(to.y(), to.x()) / step) * step;
                to = QPointF(std::cos(a), std::sin(a)) * l;
            }
            s.vertices = {-to / 2, to / 2};
            s.headEnd = m_arrow;
            s.headStart = m_arrow && c.options.value(QStringLiteral("double")).toBool();
        } else {
            double w = std::max(MinObjectSize, std::abs(to.x())), h = std::max(MinObjectSize, std::abs(to.y()));
            if (shift) w = h = std::max(w, h);
            to = {std::copysign(w, to.x()), std::copysign(h, to.y())};
            w /= 2; h /= 2;
            s.kind = ShapeKind::Polygon;
            if (kind == u"ellipse") { s.kind = ShapeKind::Ellipse; s.vertices = {{w, h}}; }
            else if (kind == u"triangle") s.vertices = {{0, -h}, {w, h}, {-w, h}};
            else if (kind == u"diamond") s.vertices = {{0, -h}, {w, 0}, {0, h}, {-w, 0}};
            else s.vertices = {{-w, -h}, {w, -h}, {w, h}, {-w, h}};
        }
        Object o;
        o.id = m_id;
        o.origin = m_start.board + to / 2;
        o.data = std::move(s);
        return makeObject(std::move(o));
    }

    Actions& m_actions;
    const std::unique_ptr<ITool> m_select;
    const bool m_arrow;
    bool m_down = false, m_handle = false;    // drawing; or at a handle of the selection
    PointerEvent m_start;
    ObjectId m_id;
};

}  // namespace

std::unique_ptr<ITool> makeShapeTool(Actions& a, bool arrow) { return std::make_unique<ShapeTool>(a, arrow); }
}  // namespace wb::edit
