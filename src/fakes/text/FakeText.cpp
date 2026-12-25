// Stand-in: shows text, but cannot edit it. The tools place a sample.
#include "Services.h"
#include <QTextCursor>
#include <QTextOption>
namespace wb {
namespace {
const QVector<TextRun>* runsOf(const Object& o) {
    if (const auto* t = o.as<TextBoxData>()) return &t->runs;
    if (const auto* n = o.as<NoteData>()) return &n->runs;
    return nullptr;
}
QSizeF boxOf(const Object& o) {
    if (const auto* t = o.as<TextBoxData>()) return {t->width, t->height};
    if (const auto* n = o.as<NoteData>()) return n->size;
    return {};
}
struct Layout final : ITextLayout {
    std::shared_ptr<QTextDocument> layout(const Object& o) const override {
        auto d = std::make_shared<QTextDocument>();
        d->setDocumentMargin(0);
        d->setUseDesignMetrics(true);
        QTextCursor c(d.get());
        if (const auto* runs = runsOf(o)) for (const auto& r : *runs) {
            QFont f(r.family.isEmpty() ? QStringLiteral("Segoe UI") : r.family);
            f.setPixelSize(std::max(1, qRound(r.size)));
            f.setBold(r.bold); f.setItalic(r.italic); f.setUnderline(r.underline);
            f.setHintingPreference(QFont::PreferNoHinting);
            QTextCharFormat fmt;
            fmt.setFont(f);
            fmt.setForeground(QColor(r.color));
            c.insertText(r.text, fmt);
        }
        const auto* t = o.as<TextBoxData>();
        d->setTextWidth(t && t->autoWidth ? -1 : boxOf(o).width() - (t ? 0 : 24));
        return d;
    }
    QPointF topLeft(const Object& o) const override {
        const QSizeF s = boxOf(o);
        const double m = o.as<NoteData>() ? 12 : 0;
        return {-s.width() / 2 + m, -s.height() / 2 + m};
    }
    double textScale(const Object&) const override { return 1; }
};
struct Editing final : ITextEditing {
    void setContext(ToolContext*) override {}
    void begin(ObjectId) override {}
    void commit() override {}
    bool active() const override { return false; }
    ObjectId current() const override { return {}; }
    TextRun currentFormat() const override { return {}; }
    void applyFormat(const QVariantMap&) override {}
};
template <bool Note> struct Place final : ITool {
    void event(const PointerEvent& e, ToolContext& c) override {
        if (e.phase != Phase::Press) return;
        Object o;
        o.origin = e.board;
        const QVector<TextRun> runs{TextRun{QStringLiteral("Text"), {}, 20, false, false, false, 0xff1f1f1f}};
        if constexpr (Note) o.data = NoteData{{200, 200}, c.options.value(QStringLiteral("fill"), 0xfffff2a8u).toUInt() | 0xff000000, runs};
        else o.data = TextBoxData{120, 28, runs, false};
        c.session.document().apply({QStringLiteral("Text"), {{nullptr, makeObject(std::move(o))}}, {}, {}});
    }
    void cancel(ToolContext&) override {}
    QCursor cursor() const override { return Qt::IBeamCursor; }
};
}  // namespace
void installText(Services& s) {
    s.text = s.make<Layout>();
    s.textEditing = s.make<Editing>();
    s.tools.insert(ToolId::Text, [] { return std::make_unique<Place<false>>(); });
    s.tools.insert(ToolId::Note, [] { return std::make_unique<Place<true>>(); });
}
}  // namespace wb
