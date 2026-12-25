// Stand-in: grey boxes instead of pictures.
#include "Services.h"
#include <QBuffer>
#include <QPainter>
namespace wb {
namespace {
struct Source final : IContentSource {
    QImage picture(const Object& o, QSize px, QRectF, IAssetStore&) override {
        QImage i(px.expandedTo({1, 1}).boundedTo({2048, 2048}), QImage::Format_ARGB32_Premultiplied);
        i.fill(o.as<EmojiData>() ? 0xffffc83d : 0xffc8c8c8);
        return i;
    }
    void paint(QPainter& p, const Object& o, IAssetStore&) override {
        p.fillRect(localBounds(o), QColor(o.as<EmojiData>() ? 0xffffc83d : 0xffc8c8c8));
    }
    QByteArray emojiSvg(const QString&) const override { return {}; }
    void release(IAssetStore&) override {}
};
struct Import final : IContentImport {
    void setContext(ToolContext* c) override { m_context = c; }
    void addFiles(const QStringList& files, QPointF at) override {
        for (const auto& f : files) {
            const QImage i(f);
            if (i.isNull()) emit failed(tr("This file cannot be read: %1").arg(f)); else addImage(i, at);
        }
    }
    void addImage(const QImage& i, QPointF at) override {
        if (!m_context || i.isNull()) return;
        QByteArray b;
        QBuffer buffer(&b);
        i.save(&buffer, "PNG");
        Object o;
        o.origin = at;
        o.data = ImageData{m_context->session.assets().put(b, QStringLiteral("image/png")), i.size(), i.size()};
        const ObjectPtr p = makeObject(std::move(o));
        m_context->session.document().apply({tr("Add image"), {{nullptr, p}}, {}, {}});
        emit added({p->id});
    }
    void addPdf(const QString&, QVector<int>, const QString&, QPointF) override { emit failed(tr("PDFs are not available yet.")); }
    ToolContext* m_context = nullptr;
};
struct PlaceEmoji final : ITool {
    void event(const PointerEvent& e, ToolContext& c) override {
        if (e.phase != Phase::Press) return;
        Object o;
        o.origin = e.board;
        o.data = EmojiData{c.options.value(QStringLiteral("code"), QStringLiteral("1f600")).toString(), 64};
        c.session.document().apply({QStringLiteral("Add emoji"), {{nullptr, makeObject(std::move(o))}}, {}, {}});
    }
    void cancel(ToolContext&) override {}
    QCursor cursor() const override { return Qt::CrossCursor; }
};
}  // namespace
void installContent(Services& s) {
    s.content = s.make<Source>();
    s.import = s.make<Import>();
    s.tools.insert(ToolId::Emoji, [] { return std::make_unique<PlaceEmoji>(); });
}
}  // namespace wb
