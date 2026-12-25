// Moves the view with the pointer.
#pragma once
#include "Tools.h"

namespace wb {

class PanTool final : public ITool {
public:
    void event(const PointerEvent& e, ToolContext& c) override {
        if (e.phase == Phase::Press) {
            m_down = true;
            m_last = e.screen;
        } else if (m_down && (e.phase == Phase::Move || e.phase == Phase::Release)) {
            if (e.screen != m_last) {
                Viewport v = c.canvas.view();
                v.center -= (e.screen - m_last) / v.zoom;
                m_last = e.screen;
                c.canvas.setView(v, false);
            }
            if (e.phase == Phase::Release) m_down = false;
        } else if (e.phase == Phase::Cancel) {
            m_down = false;
        }
    }
    void cancel(ToolContext&) override { m_down = false; }
    QCursor cursor() const override { return m_down ? Qt::ClosedHandCursor : Qt::OpenHandCursor; }
private:
    bool m_down = false;
    QPointF m_last;
};

}  // namespace wb
