// Stand-in: mouse only. The left button uses the current tool, the middle button pans, the wheel zooms.
#include "Services.h"
#include <QMouseEvent>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <cmath>
#include <map>

namespace wb {
namespace {

struct Draw final : ITool {
    explicit Draw(Services& s) : m_stroke(s.newStroke()) {}
    void event(const PointerEvent& e, ToolContext& c) override {
        if (e.phase == Phase::Press) { m_down = true; m_stroke->begin(c.pen, c.canvas.view().zoom); }
        if (!m_down) return;
        if (e.phase == Phase::Cancel) { cancel(c); return; }
        m_stroke->add({e.board, e.pressure, e.hasPressure, e.timeUs});
        c.canvas.setLive(&m_stroke->live());
        if (e.phase != Phase::Release) return;
        m_down = false;
        const ObjectPtr o = m_stroke->finish();
        c.canvas.setLive(nullptr);
        if (o) c.session.document().apply({QStringLiteral("Draw"), {{nullptr, o}}, {}, {}});
    }
    void cancel(ToolContext& c) override { m_down = false; m_stroke->cancel(); c.canvas.setLive(nullptr); }
    QCursor cursor() const override { return Qt::CrossCursor; }
    std::unique_ptr<IStrokeBuilder> m_stroke;
    bool m_down = false;
};
struct Pan final : ITool {
    void event(const PointerEvent& e, ToolContext& c) override {
        if (e.phase == Phase::Press) { m_down = true; m_last = e.screen; }
        if (e.phase == Phase::Move && m_down) {
            Viewport v = c.canvas.view();
            v.center -= (e.screen - m_last) / v.zoom;
            m_last = e.screen;
            c.canvas.setView(v, false);
        }
        if (e.phase == Phase::Release || e.phase == Phase::Cancel) m_down = false;
    }
    void cancel(ToolContext&) override { m_down = false; }
    QCursor cursor() const override { return Qt::OpenHandCursor; }
    bool m_down = false;
    QPointF m_last;
};

class Router final : public IPointerRouter {
public:
    explicit Router(Services& s) : m_services(s) {}
    void attach(QQuickWindow* w, ToolContext* c) override {
        cancelGesture();
        if (m_window) m_window->removeEventFilter(this);
        m_window = w; m_context = c;
        if (w) w->installEventFilter(this);
        if (c) { m_tool[Device::Mouse] = c->settings.mouseTool(); m_tool[Device::Pen] = c->settings.tabletTool(); emit toolChanged(); }
    }
    ToolId tool(Device d) const override { const auto it = m_tool.find(d); return it == m_tool.end() ? ToolId::Select : it->second; }
    void setTool(Device d, ToolId t, QVariantMap o) override { m_tool[d] = t; m_options[d] = o; emit toolChanged(); }
    QVariantMap toolOptions(Device d) const override { const auto it = m_options.find(d); return it == m_options.end() ? QVariantMap() : it->second; }
    Device lastUiDevice() const override { return Device::Mouse; }
    bool tabletSeen() const override { return false; }
    bool cancelGesture() override {
        if (!m_active || !m_context) return false;
        m_active->cancel(*m_context);
        m_active = nullptr;
        return true;
    }
private:
    static bool blocked(QQuickItem* item, QPointF scene) {
        const auto children = item->childItems();
        for (auto it = children.crbegin(); it != children.crend(); ++it) {
            QQuickItem* c = *it;
            if (!c->isVisible()) continue;
            if (blocked(c, scene)) return true;
            if (c->property("blocksCanvas").toBool() && c->contains(c->mapFromScene(scene))) return true;
        }
        return false;
    }
    ITool* get(ToolId id) {
        auto& t = m_tools[id];
        if (!t) t = m_services.newTool(id);
        return t.get();
    }
    bool eventFilter(QObject*, QEvent* ev) override {
        if (!m_context) return false;
        QQuickItem* canvas = m_context->canvas.item();
        if (ev->type() == QEvent::Wheel) {
            auto* w = static_cast<QWheelEvent*>(ev);
            if (blocked(m_window->contentItem(), w->position())) return false;
            m_context->canvas.zoomAt(canvas->mapFromScene(w->position()), std::pow(1.2, w->angleDelta().y() / 120.0));
            return true;
        }
        Phase phase;
        switch (ev->type()) {
        case QEvent::MouseButtonDblClick:
        case QEvent::MouseButtonPress: phase = Phase::Press; break;
        case QEvent::MouseMove: phase = m_active ? Phase::Move : Phase::Hover; break;
        case QEvent::MouseButtonRelease: phase = Phase::Release; break;
        default: return false;
        }
        auto* e = static_cast<QMouseEvent*>(ev);
        if (phase == Phase::Press) {
            if (m_active) return true;
            if (blocked(m_window->contentItem(), e->scenePosition())) return false;
            m_active = get(e->button() == Qt::MiddleButton || e->button() == Qt::RightButton ? ToolId::Pan : tool(Device::Mouse));
        }
        ITool* t = m_active ? m_active : phase == Phase::Hover ? get(tool(Device::Mouse)) : nullptr;
        if (!t) return false;
        PointerEvent p;
        p.phase = phase;
        p.screen = canvas->mapFromScene(e->scenePosition());
        p.board = m_context->canvas.toBoard(p.screen);
        p.buttons = e->buttons();
        p.modifiers = e->modifiers();
        p.clicks = ev->type() == QEvent::MouseButtonDblClick ? 2 : 1;
        p.timeUs = qint64(e->timestamp()) * 1000;
        m_context->options = toolOptions(Device::Mouse);
        t->event(p, *m_context);
        if (phase == Phase::Release) m_active = nullptr;
        return phase != Phase::Hover;
    }
    Services& m_services;
    QPointer<QQuickWindow> m_window;
    ToolContext* m_context = nullptr;
    std::map<Device, ToolId> m_tool;
    std::map<Device, QVariantMap> m_options;
    std::map<ToolId, std::unique_ptr<ITool>> m_tools;
    ITool* m_active = nullptr;
};
}  // namespace

void installInput(Services& s) {
    s.router = s.make<Router>(s);
    s.tools.insert(ToolId::Draw, [&s] { return std::make_unique<Draw>(s); });
    s.tools.insert(ToolId::Pan, [] { return std::make_unique<Pan>(); });
}
}  // namespace wb
