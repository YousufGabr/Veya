#include "EmojiTool.h"

namespace wb::content {

ObjectPtr newEmoji(const QString& code, QPointF at) {
    Object o;
    o.origin = at;
    o.data = EmojiData{code, EmojiUnits};
    return makeObject(std::move(o));
}
void addEmoji(IBoardSession& s, const QString& code, QPointF at) {
    if (!s.readOnly() && !code.isEmpty())
        s.document().apply({QCoreApplication::translate("wb::content", "Add emoji"), {{nullptr, newEmoji(code, at)}}, {}, {}});
}

void EmojiTool::event(const PointerEvent& e, ToolContext& c) {
    switch (e.phase) {
    case Phase::Press:
        if (c.session.readOnly()) return;
        m_shown = newEmoji(c.options.value(QStringLiteral("code"), QStringLiteral("1f600")).toString(), e.board);
        c.canvas.setPreview({m_shown});
        break;
    case Phase::Move:
        if (!m_shown) return;
        m_shown = moved(m_shown, e.board - m_shown->origin);
        c.canvas.setPreview({m_shown});
        break;
    case Phase::Release: {
        if (!m_shown) return;
        const QString code = m_shown->as<EmojiData>()->code;
        cancel(c);
        addEmoji(c.session, code, e.board);
        break;
    }
    case Phase::Cancel: cancel(c); break;
    default: break;
    }
}
void EmojiTool::cancel(ToolContext& c) {
    if (!m_shown) return;
    m_shown.reset();
    c.canvas.setPreview({});
}

}  // namespace wb::content
