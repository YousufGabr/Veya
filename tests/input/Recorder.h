// Tools that write down what the router sends them.
#pragma once
#include "PointerRouter.h"
#include "TestBoard.h"

namespace wbtest {
struct Entry { wb::ToolId tool; wb::PointerEvent e; bool cancelled = false; QVariantMap options; };
struct Log {
    QList<Entry> all;
    // e.g. "Draw:press Draw:release"; movements and hovering left out
    QString text() const {
        QStringList out;
        static const char* names[] = {"Select", "Draw", "Erase", "Pan", "Text", "Note", "Emoji", "Shape", "Arrow"};
        for (const auto& x : all) {
            const QString n = QString::fromLatin1(names[int(x.tool)]);
            if (x.cancelled) out << n + QStringLiteral(":cancel");
            else if (x.e.phase == wb::Phase::Press) out << n + QStringLiteral(":press");
            else if (x.e.phase == wb::Phase::Release) out << n + QStringLiteral(":release");
        }
        return out.join(u' ');
    }
    QString take() { const QString t = text(); all.clear(); return t; }
    int count(wb::Phase p) const { int n = 0; for (const auto& x : all) n += !x.cancelled && x.e.phase == p; return n; }
    std::optional<wb::ToolId> hovering() const {
        for (auto i = all.crbegin(); i != all.crend(); ++i) if (!i->cancelled && i->e.phase == wb::Phase::Hover) return i->tool;
        return {};
    }
};
struct RecordingTool final : wb::ITool {
    RecordingTool(Log& l, wb::ToolId i) : log(l), id(i) {}
    void event(const wb::PointerEvent& e, wb::ToolContext& c) override {
        log.all << Entry{id, e, false, c.options};
        down = e.phase == wb::Phase::Press || (down && e.phase == wb::Phase::Move);
    }
    void cancel(wb::ToolContext&) override { if (down) log.all << Entry{id, {}, true, {}}; down = false; }
    QCursor cursor() const override { return Qt::CrossCursor; }
    Log& log;
    wb::ToolId id;
    bool down = false;
};
// Replaces all tools of a board that has not been used yet.
inline void record(TestBoard& b, Log& log) {
    using wb::ToolId;
    for (const ToolId t : {ToolId::Select, ToolId::Draw, ToolId::Erase, ToolId::Pan, ToolId::Text, ToolId::Note, ToolId::Emoji, ToolId::Shape, ToolId::Arrow})
        b.services.tools[t] = [&log, t] { return std::make_unique<RecordingTool>(log, t); };
}
inline void key(TestBoard& b, QEvent::Type t, int k, Qt::KeyboardModifiers m = {}, bool repeat = false) {
    QKeyEvent e(t, k, m, k == Qt::Key_Space ? QStringLiteral(" ") : QString(), repeat);
    QCoreApplication::sendEvent(&b.view, &e);
}
inline wb::PointerRouter& router(TestBoard& b) { return *dynamic_cast<wb::PointerRouter*>(b.services.router); }
}  // namespace wbtest
