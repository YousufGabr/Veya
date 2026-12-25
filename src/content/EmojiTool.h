#pragma once
#include "Tools.h"

namespace wb::content {

inline constexpr float EmojiUnits = 64;
ObjectPtr newEmoji(const QString& code, QPointF at);
void addEmoji(IBoardSession&, const QString& code, QPointF at);

// Shows the emoji while the button is held and places it on release. Stays active.
class EmojiTool final : public ITool {
public:
    void event(const PointerEvent&, ToolContext&) override;
    void cancel(ToolContext&) override;
    QCursor cursor() const override { return Qt::CrossCursor; }
private:
    ObjectPtr m_shown;
};

}  // namespace wb::content
