#include "BoardPainter.h"
#include "PenFilter.h"
#include "SvgCleaner.h"
#include <QSvgRenderer>
#include <cmath>

namespace wb::exporting {

std::optional<InkLook> inkLook(const Object& o) {
    return std::visit([](const auto& d) -> std::optional<InkLook> {
        if constexpr (requires { d.texture; }) return InkLook{d.color | 0xff000000, d.texture};
        else return {};
    }, o.data);
}
bool isHighlighter(const Object& o) {
    const auto look = inkLook(o);
    return look && look->texture == Texture::Highlighter;
}
QRectF paperRect(const NoteData& n) { return {-n.size.width() / 2, -n.size.height() / 2, n.size.width(), n.size.height()}; }

QRectF drawnBounds(const Object& o) {
    const auto* n = o.as<NoteData>();
    if (!n) return worldBounds(o);
    return worldTransform(o).mapRect(paperRect(*n) | shadowOf(*n).first().rect);
}
QVector<ShadowStep> shadowOf(const NoteData& n) {
    QVector<ShadowStep> out;
    const QRectF paper = paperRect(n).translated(0, ShadowDown);
    for (int k = 0; k < ShadowSteps; ++k) {
        const double r = ShadowBlur * (1 - (k + 0.5) / ShadowSteps);
        out << ShadowStep{paper.adjusted(-r, -r, r, r), r};
    }
    return out;
}
double shadowStepOpacity() { return 1 - std::pow(1 - ShadowOpacity, 1.0 / ShadowSteps); }

PatternLook patternLook(const BoardStyle& s) {
    // The same as on the canvas at 100 %, where dots are stronger than lines.
    const int alpha = qRound((isDark(s.background) ? 50 : 40) * (s.pattern == Pattern::Dots ? 1.6 : 1));
    return {isDark(s.background) ? QColor(255, 255, 255, alpha) : QColor(0, 0, 0, alpha)};
}

// How much of the paper an ink object covers, roughly.
static double coveredArea(const Object& o) {
    const auto length = [](const auto& points, bool closed) {
        double sum = 0;
        for (qsizetype i = closed ? 0 : 1; i < points.size(); ++i) {
            const auto &a = points[i ? i - 1 : points.size() - 1], &b = points[i];
            sum += std::hypot(b.x() - a.x(), b.y() - a.y());
        }
        return sum;
    };
    if (const auto* s = o.as<StrokeData>()) {
        QPolygonF line;
        for (const auto& p : s->points) line << QPointF(p.x, p.y);
        return (length(line, false) + s->thickness) * s->thickness;
    }
    if (const auto* s = o.as<ShapeData>()) {
        if (s->kind == ShapeKind::Ellipse && !s->vertices.isEmpty())
            return M_PI * (s->vertices[0].x() + s->vertices[0].y()) * s->thickness;
        return (length(s->vertices, s->kind == ShapeKind::Polygon) + 4 * s->thickness) * s->thickness;
    }
    double sum = 0;
    if (const auto* f = o.as<FragmentData>())
        for (qsizetype k = 0; k < f->rings.size(); ++k) {
            const auto& r = f->rings[k];
            double a = 0;
            for (qsizetype i = 0; i < r.size(); ++i) { const auto &p = r[i], &q = r[(i + 1) % r.size()]; a += p.x() * q.y() - q.x() * p.y(); }
            sum += (k ? -0.5 : 0.5) * std::abs(a);
        }
    return std::max(sum, 1.0);
}

BoardPainter::BoardPainter(const Services& s, IAssetStore& a, const BoardSnapshot& b, double tolerance)
    : m_services(s), m_assets(a), m_style(b.style), m_tolerance(tolerance) {
    QHash<ObjectId, double> areas;
    double sum = 0;
    for (const auto& o : b.objects) {
        const auto look = inkLook(*o);
        if (!look || look->texture != Texture::Pencil) continue;
        const double v = coveredArea(*o);
        areas.insert(o->id, v);
        sum += v;
    }
    // Shared by area, so the grain is equally fine everywhere. A quarter is kept for a minimum for tiny objects.
    const double least = std::min(200.0, 0.25 * GrainPoints / double(std::max<qsizetype>(1, areas.size())));
    for (auto i = areas.cbegin(); i != areas.cend(); ++i) m_grain.insert(i.key(), qsizetype(least + 0.75 * GrainPoints * i.value() / sum));
}

qsizetype BoardPainter::grainPoints(const Object& o) const { return m_grain.value(o.id, 200); }

QVector<QPolygonF> BoardPainter::inkRings(const Object& o) const {
    const auto look = inkLook(o);
    if (!look) return {};
    return look->texture == Texture::Pencil ? m_services.ink->grainOutline(o, grainPoints(o)) : m_services.ink->outline(o, m_tolerance);
}

QPainterPath BoardPainter::pathOf(const QVector<QPolygonF>& rings, const QRectF& visible) {
    QPainterPath path;
    qsizetype count = 0;
    for (const auto& r : rings) count += r.size() + 2;
    if (visible.isEmpty()) path.reserve(int(count));
    for (const auto& r : rings) {
        if (r.size() < 3) continue;
        if (!visible.isEmpty()) {
            const QRectF b = r.boundingRect();        // QRectF::intersects is false for flat rectangles
            if (b.right() < visible.left() || b.left() > visible.right() || b.bottom() < visible.top() || b.top() > visible.bottom()) continue;
        }
        path.moveTo(r[0]);
        for (qsizetype i = 1; i < r.size(); ++i) path.lineTo(r[i]);
        path.closeSubpath();
    }
    return path;
}

void BoardPainter::background(QPainter& p, const QRectF& area, bool pattern) const {
    p.fillRect(area, QColor(m_style.background));
    const double s = m_style.spacing;
    const QTransform t = p.transform();
    if (!pattern || m_style.pattern == Pattern::None || s <= 0) return;
    // Only pictures can be too small for the pattern; a PDF can be enlarged.
    const bool pixels = p.device()->devType() == QInternal::Image;
    if (pixels && s * std::abs(t.m22()) < MinPatternPixels) return;
    const PatternLook look = patternLook(m_style);
    p.save();
    const double left = std::ceil(area.left() / s) * s, top = std::ceil(area.top() / s) * s;   // multiples from the board's origin
    if (m_style.pattern == Pattern::Dots && pixels) {
        p.setPen(Qt::NoPen);
        p.setBrush(look.color);
        for (double y = top - s; y <= area.bottom() + s; y += s)
            for (double x = left - s; x <= area.right() + s; x += s) p.drawEllipse(QPointF(x, y), look.dotRadius, look.dotRadius);
    } else if (m_style.pattern == Pattern::Dots) {
        // A row of dots is one dashed line with round ends, so a large board needs few objects.
        QPen pen(look.color, 2 * look.dotRadius, Qt::CustomDashLine, Qt::RoundCap);
        pen.setDashPattern({0.001, s / (2 * look.dotRadius) - 0.001});
        p.setPen(pen);
        for (double y = top; y <= area.bottom(); y += s) p.drawLine(QPointF(left, y), QPointF(area.right(), y));
    } else {
        p.setPen(QPen(look.color, look.lineWidth, Qt::SolidLine, Qt::FlatCap));
        // One path for all, so crossings are not darker.
        QPainterPath lines;
        for (double y = top; y <= area.bottom(); y += s) { lines.moveTo(area.left(), y); lines.lineTo(area.right(), y); }
        if (m_style.pattern == Pattern::Grid)
            for (double x = left; x <= area.right(); x += s) { lines.moveTo(x, area.top()); lines.lineTo(x, area.bottom()); }
        p.drawPath(lines);
    }
    p.restore();
}

void BoardPainter::setVectorEmoji(EmojiTable typed, const QHash<QString, QByteArray>& svg) {
    m_vectorEmoji = true;
    m_textEmoji = std::move(typed);
    for (auto i = svg.cbegin(); i != svg.cend(); ++i) m_emojiSvg.insert(i.key(), vectorOnly(i.value()));
}

void BoardPainter::drawContent(QPainter& p, const Object& o) const {
    if (const auto* e = o.as<EmojiData>(); e && m_vectorEmoji) {
        QSvgRenderer svg(m_emojiSvg.value(e->code));
        if (svg.isValid()) {
            svg.setAspectRatioMode(Qt::KeepAspectRatio);       // a few files are not square
            withoutEmptyPens(p, [&](QPainter& q) { svg.render(&q, localBounds(o)); });
            return;
        }
    }
    if (p.device()->devType() == QInternal::Image) m_services.content->paint(p, o, m_assets);
    else withoutEmptyPens(p, [&](QPainter& q) { m_services.content->paint(q, o, m_assets); });
}

void BoardPainter::drawText(QPainter& p, const Object& o) const {
    const auto doc = m_services.text->layout(o);
    if (!doc) return;
    const auto emoji = m_vectorEmoji ? takeEmoji(*doc, m_textEmoji) : QVector<PlacedEmoji>();
    p.translate(m_services.text->topLeft(o));
    const double scale = m_services.text->textScale(o);
    p.scale(scale, scale);
    if (emoji.isEmpty()) doc->drawContents(&p); else withoutEmptyPens(p, [&](QPainter& q) { doc->drawContents(&q); });
    for (const auto& e : emoji) {
        if (e.code.isEmpty()) { p.fillPath(e.outline, e.color); continue; }
        Object q;
        q.data = EmojiData{e.code, float(e.box.width())};
        p.save();
        p.translate(e.box.center());
        drawContent(p, q);
        p.restore();
    }
}

void BoardPainter::draw(QPainter& p, const Object& o, const QPainterPath& ink, bool blend) const {
    p.save();
    p.setTransform(worldTransform(o), true);
    if (const auto look = inkLook(o)) {
        if (blend && look->texture == Texture::Highlighter)
            p.setCompositionMode(isDark(m_style.background) ? QPainter::CompositionMode_Lighten : QPainter::CompositionMode_Darken);
        p.fillPath(ink, QColor(look->texture == Texture::Highlighter ? highlighterOn(look->color, isDark(m_style.background)) : look->color));
    } else if (o.type() == ObjectType::TextBox || o.type() == ObjectType::Note) {
        if (const auto* n = o.as<NoteData>()) {
            const QColor shade = QColor::fromRgbF(0, 0, 0, float(shadowStepOpacity()));
            for (const auto& s : shadowOf(*n)) {
                QPainterPath path;
                path.addRoundedRect(s.rect, s.radius, s.radius);
                p.fillPath(path, shade);
            }
            p.fillRect(paperRect(*n), QColor(n->fill));
        }
        drawText(p, o);
    } else {
        drawContent(p, o);
    }
    p.restore();
}

}  // namespace wb::exporting
