// The tools Text and Note, and the module's install function.
#include "Services.h"
#include "TextEditing.h"
#include <QQmlEngine>
#include <cmath>

namespace wb {
namespace {

constexpr double DragPx = 8;

struct TextTool final : ITool {
    explicit TextTool(TextEditing& e) : m_editing(e) {}
    void event(const PointerEvent& e, ToolContext& c) override {
        switch (e.phase) {
        case Phase::Press:
            m_down = true;
            m_dragging = false;
            m_start = e.board;
            m_startScreen = e.screen;
            m_target = textAt(c, e.board);
            // A click that ends editing does not start another text.
            m_ignore = m_editing.pressEndedEditing() || m_editing.active();
            if (m_editing.active() && m_editing.current() != m_target) m_editing.finish(true);
            break;
        case Phase::Move:
            if (!m_down || !m_target.isNull()) break;
            m_dragging |= std::hypot(e.screen.x() - m_startScreen.x(), e.screen.y() - m_startScreen.y()) > DragPx;
            if (m_dragging) c.canvas.setMarquee(QRectF(m_start, e.board).normalized());
            break;
        case Phase::Release:
            if (!m_down) break;
            m_down = false;
            if (m_dragging) c.canvas.setMarquee({});
            if (!m_target.isNull()) m_editing.start(m_target, m_start);
            else if (m_dragging) place(c, e.device, QRectF(m_start, e.board).normalized());
            else if (!m_ignore) place(c, e.device, {});
            break;
        case Phase::Cancel: cancel(c); break;
        case Phase::Hover: break;
        }
    }
    void cancel(ToolContext& c) override {
        if (m_down && m_dragging) c.canvas.setMarquee({});
        m_down = m_dragging = false;
    }
    QCursor cursor() const override { return Qt::IBeamCursor; }

private:
    static ObjectId textAt(ToolContext& c, QPointF board) {
        const auto v = c.session.document().query(QRectF(board, QSizeF()));
        for (auto it = v.crbegin(); it != v.crend(); ++it) {
            const Object& o = **it;
            if (isInk(o.type()) || !localBounds(o).contains(worldTransform(o).inverted().map(board))) continue;
            return isText(o.type()) ? o.id : ObjectId();   // a picture on top of it: write on the picture
        }
        return {};
    }
    void place(ToolContext& c, Device device, const QRectF& area) {
        if (c.session.readOnly()) return;
        // The size of an empty line in the current format, so that typing starts where the click was.
        TextRun sample = m_editing.newTextFormat(false);
        sample.text = QStringLiteral("x");
        Object o;
        TextBoxData t;
        t.runs = {sample};
        t.autoWidth = area.isNull();
        t.width = float(area.isNull() ? 2 : std::max(area.width(), double(sample.size)));
        t.height = 0;
        o.data = t;
        const float height = std::get<TextBoxData>(m_editing.layout().fitted(o, 0).data).height;
        t.runs.clear();
        t.height = height;
        o.data = t;
        const double top = area.isNull() ? m_start.y() - height / 2 : area.top();
        const double left = area.isNull() ? m_start.x() : area.left();
        o.origin = {left + t.width / 2, top + height / 2};
        // One text at a time, as in Microsoft Whiteboard. Before the editing starts, because a change of the tool ends it.
        if (c.services.router) c.services.router->setTool(device, ToolId::Select);
        m_editing.create(o);
    }
    TextEditing& m_editing;
    bool m_down = false, m_dragging = false, m_ignore = false;
    QPointF m_start, m_startScreen;
    ObjectId m_target;
};

struct NoteTool final : ITool {
    explicit NoteTool(TextEditing& e) : m_editing(e) {}
    void event(const PointerEvent& e, ToolContext& c) override {
        switch (e.phase) {
        case Phase::Press:
            m_down = !m_editing.pressEndedEditing() && !m_editing.active();
            if (m_editing.active()) m_editing.finish(true);
            m_id = newId();
            [[fallthrough]];
        case Phase::Move:
            if (m_down && !c.session.readOnly()) c.canvas.setPreview({makeObject(note(e.board, c))});
            break;
        case Phase::Release:
            if (!m_down) break;
            cancel(c);
            m_editing.create(note(e.board, c));
            break;
        case Phase::Cancel: cancel(c); break;
        case Phase::Hover: break;
        }
    }
    void cancel(ToolContext& c) override {
        if (m_down) c.canvas.setPreview({});
        m_down = false;
    }
    QCursor cursor() const override { return Qt::CrossCursor; }

private:
    Object note(QPointF at, const ToolContext& c) const {
        NoteData n;
        const QVariant fill = c.options.value(QStringLiteral("fill"));
        if (fill.isValid()) n.fill = (fill.typeId() == QMetaType::QColor ? fill.value<QColor>().rgb() : fill.toUInt()) | 0xff000000;
        Object o;
        o.id = m_id;
        o.origin = at;
        o.data = n;
        return o;
    }
    TextEditing& m_editing;
    bool m_down = false;
    ObjectId m_id;
};

}  // namespace

void installText(Services& s) {
    auto* layout = s.make<TextLayout>();
    auto* editing = s.make<TextEditing>(*layout);
    s.text = layout;
    s.textEditing = editing;
    s.tools.insert(ToolId::Text, [editing] { return std::make_unique<TextTool>(*editing); });
    s.tools.insert(ToolId::Note, [editing] { return std::make_unique<NoteTool>(*editing); });
    qmlRegisterSingletonInstance("Whiteboard.Text", 1, 0, "TextEditor", editing);
}
}  // namespace wb
