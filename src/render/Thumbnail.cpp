#include "Thumbnail.h"
#include "Mesh.h"
#include <QPainter>
#include <QPainterPath>
#include <QTextDocument>
#include <algorithm>

namespace wb::render {
namespace {
void drawInk(QPainter& p, const Object& o, const IInkGeometry& ink, double scale, bool dark) {
    Texture texture = Texture::Pen;
    QColor color;
    std::visit([&](const auto& d) { if constexpr (requires { d.texture; }) { texture = d.texture; color = QColor(d.color); } }, o.data);
    if (texture == Texture::Pencil) color.setAlphaF(0.7f);       // the average of the grain
    if (texture == Texture::Highlighter) color = QColor(highlighterOn(color.rgb(), dark));
    if (texture == Texture::Highlighter) p.setCompositionMode(dark ? QPainter::CompositionMode_Lighten : QPainter::CompositionMode_Darken);
    if (const auto* s = o.as<StrokeData>(); s && s->points.size() > 1 && s->thickness * scale < 2.5) {
        QPolygonF line;                                          // thin lines: much faster than the outline
        QPointF last;
        for (const auto& q : s->points) {
            const QPointF at(q.x, q.y);
            if (line.isEmpty() || (at - last).manhattanLength() * scale > 0.7) { line << at; last = at; }
        }
        line << QPointF(s->points.last().x, s->points.last().y);
        const double wide = s->thickness * scale;
        if (wide < 0.6) color.setAlphaF(color.alphaF() * float(std::max(0.35, wide / 0.6)));   // stays visible
        p.setPen(QPen(color, std::max(s->thickness * 1.0, 0.6 / scale), Qt::SolidLine, texture == Texture::Highlighter ? Qt::FlatCap : Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(line);
        return;
    }
    QPainterPath path;
    for (const auto& r : ink.outline(o, std::clamp(0.2 / scale, 0.01, 4.0))) { path.addPolygon(r); path.closeSubpath(); }
    p.fillPath(path, color);
}
}  // namespace

QImage thumbnail(const QVector<ObjectPtr>& objects, const BoardStyle& style, QSize max, const Services& s, IAssetStore* assets, const std::atomic<bool>& cancelled) {
    max = max.boundedTo({640, 4096}).expandedTo({1, 1});
    double x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
    for (const auto& o : objects) {
        const QRectF b = worldBounds(*o);
        x0 = std::min(x0, b.left()); y0 = std::min(y0, b.top()); x1 = std::max(x1, b.right()); y1 = std::max(y1, b.bottom());
    }
    QRectF all = x0 <= x1 ? QRectF(x0, y0, x1 - x0, y1 - y0) : QRectF(0, 0, 640, 400);
    const double margin = std::max(32.0, std::max(all.width(), all.height()) * 0.04);
    all.adjust(-margin, -margin, margin, margin);
    const double scale = std::min({max.width() / all.width(), max.height() / all.height(), 2.0});
    QImage image(QSize(qRound(all.width() * scale), qRound(all.height() * scale)).expandedTo({1, 1}).boundedTo(max), QImage::Format_ARGB32_Premultiplied);
    if (image.isNull()) return {};
    image.fill(style.background | 0xff000000);
    QPainter p(&image);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform | QPainter::TextAntialiasing);
    const QTransform view = QTransform::fromTranslate(-all.center().x(), -all.center().y()) * QTransform::fromScale(scale, scale)
                          * QTransform::fromTranslate(image.width() / 2.0, image.height() / 2.0);
    const bool dark = isDark(style.background);
    for (const auto& object : objects) {
        if (cancelled) return {};
        const Object& o = *object;
        p.save();
        p.setTransform(worldTransform(o) * view);
        if (isInk(o.type())) {
            drawInk(p, o, *s.ink, scale, dark);
        } else if (o.type() == ObjectType::TextBox || o.type() == ObjectType::Note) {
            if (const auto* n = o.as<NoteData>()) {
                const QRectF paper(-n->size.width() / 2, -n->size.height() / 2, n->size.width(), n->size.height());
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(0, 0, 0, 14));             // four layers make the shadow of Mesh.h, exact enough here
                for (double m = ShadowBlur * 0.875; m > 0; m -= ShadowBlur / 4) p.drawRoundedRect(paper.translated(0, ShadowDown).adjusted(-m, -m, m, m), m, m);
                p.fillRect(paper, QColor(n->fill));
            }
            const double k = s.text->textScale(o);
            p.translate(s.text->topLeft(o));
            p.scale(k, k);
            if (const auto d = s.text->layout(o)) d->drawContents(&p);
        } else if (assets) {
            s.content->paint(p, o, *assets);
        }
        p.restore();
    }
    p.end();
    return image;
}
}  // namespace wb::render
