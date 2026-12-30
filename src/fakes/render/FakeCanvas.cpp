// Stand-in: repaints everything with QPainter. Correct, but slow with many objects.
#include "FakeCanvas.h"
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QTimer>
#include <algorithm>
#include <cmath>

namespace wb {
Services* FakeCanvas::services = nullptr;

FakeCanvas::FakeCanvas(QQuickItem* parent) : QQuickPaintedItem(parent) { setAntialiasing(true); }

void FakeCanvas::setSession(IBoardSession* s) {
    if (m_session) m_session->document().disconnect(this);
    m_session = s;
    m_live.reset(); m_preview.clear(); m_hidden.clear(); m_faded.clear(); m_lifted.clear();
    m_frame.reset(); m_marquee.reset(); m_eraser.reset();
    if (s) {
        m_view = s->viewport();
        connect(&s->document(), &Document::changed, this, [this] { update(); });
        connect(&s->document(), &Document::reset, this, [this] { update(); });
    }
    emit viewChanged();
    update();
}

QTransform FakeCanvas::boardToScreen() const {
    QTransform t;
    t.translate(width() / 2, height() / 2);
    t.scale(m_view.zoom, m_view.zoom);
    t.translate(-m_view.center.x(), -m_view.center.y());
    return t;
}
QPointF FakeCanvas::toBoard(QPointF p) const { return m_view.center + (p - QPointF(width(), height()) / 2) / m_view.zoom; }
QPointF FakeCanvas::toScreen(QPointF p) const { return (p - m_view.center) * m_view.zoom + QPointF(width(), height()) / 2; }

void FakeCanvas::setView(Viewport v, bool) {
    v.zoom = std::clamp(v.zoom, MinZoom, MaxZoom);
    m_view = v;
    if (m_session) m_session->setViewport(v);
    emit viewChanged();
    update();
}
void FakeCanvas::zoomAt(QPointF screen, double factor) {
    const QPointF fixed = toBoard(screen);
    Viewport v = m_view;
    v.zoom = std::clamp(v.zoom * factor, MinZoom, MaxZoom);
    v.center = fixed - (screen - QPointF(width(), height()) / 2) / v.zoom;
    setView(v, false);
}
void FakeCanvas::fitContent(bool animate) {
    const QRectF r = m_session ? m_session->document().contentBounds() : QRectF();
    if (r.isNull() || width() <= 0) { setView({}, animate); return; }
    setView({r.center(), std::min({1.0, width() / (r.width() + 96), height() / (r.height() + 96)})}, animate);
}

void FakeCanvas::setLive(const LiveInk* l) { if (l) m_live = *l; else m_live.reset(); update(); }
void FakeCanvas::setPreview(const QVector<ObjectPtr>& v) { m_preview.clear(); for (const auto& o : v) m_preview.insert(o->id, o); update(); }
void FakeCanvas::lift(const QSet<ObjectId>& ids, const QTransform& t) { m_lifted = ids; m_lift = t; update(); }
void FakeCanvas::drop() { m_lifted.clear(); update(); }
void FakeCanvas::setHidden(const QSet<ObjectId>& v) { m_hidden = v; update(); }
void FakeCanvas::setFaded(const QSet<ObjectId>& v) { m_faded = v; update(); }
void FakeCanvas::setSelectionFrame(const std::optional<SelectionFrame>& v) { m_frame = v; update(); }
void FakeCanvas::setMarquee(const std::optional<QRectF>& v) { m_marquee = v; update(); }
void FakeCanvas::setEraserCircle(const std::optional<EraserCircle>& v) { m_eraser = v; update(); }

void FakeCanvas::draw(QPainter& p, const Object& o) {
    p.save();
    p.setTransform(worldTransform(o), true);
    if (isInk(o.type())) {
        QRgb color = 0;
        Texture texture = Texture::Pen;
        std::visit([&](const auto& d) { if constexpr (requires { d.texture; }) { color = d.color; texture = d.texture; } }, o.data);
        QPainterPath path;
        for (const auto& r : services->ink->outline(o, 0.1)) { path.addPolygon(r); path.closeSubpath(); }
        if (texture == Texture::Highlighter)
            p.setCompositionMode(m_session && isDark(m_session->document().style().background) ? QPainter::CompositionMode_Lighten : QPainter::CompositionMode_Darken);
        p.fillPath(path, QColor(color));
    } else if (o.type() == ObjectType::TextBox || o.type() == ObjectType::Note) {
        if (const auto* n = o.as<NoteData>())
            p.fillRect(QRectF(-n->size.width() / 2, -n->size.height() / 2, n->size.width(), n->size.height()), QColor(n->fill));
        p.translate(services->text->topLeft(o));
        p.scale(services->text->textScale(o), services->text->textScale(o));
        services->text->layout(o)->drawContents(&p);
    } else if (m_session) {
        services->content->paint(p, o, m_session->assets());
    }
    p.restore();
}

void FakeCanvas::paint(QPainter* p) {
    const BoardStyle style = m_session ? m_session->document().style() : BoardStyle();
    p->fillRect(QRectF(0, 0, width(), height()), QColor(style.background));
    const QTransform view = boardToScreen();
    p->save();
    p->setTransform(view, true);
    const QRectF visible = view.inverted().mapRect(QRectF(0, 0, width(), height()));
    if (style.pattern != Pattern::None && style.spacing * m_view.zoom > 6) {
        const float dark = isDark(style.background) ? 1.f : 0.f;
        p->setPen(QPen(QColor::fromRgbF(dark, dark, dark, float(patternOpacity(style))), 0));
        const double s = style.spacing;
        for (double y = std::floor(visible.top() / s) * s; y < visible.bottom(); y += s) {
            if (style.pattern != Pattern::Dots) p->drawLine(QPointF(visible.left(), y), QPointF(visible.right(), y));
            for (double x = std::floor(visible.left() / s) * s; x < visible.right(); x += s) {
                if (style.pattern == Pattern::Dots) p->drawEllipse(QPointF(x, y), 1, 1);
                else if (style.pattern == Pattern::Grid) p->drawLine(QPointF(x, y), QPointF(x, y + s));
            }
        }
    }
    if (m_session) {
        QSet<ObjectId> known;
        for (const auto& o : m_session->document().inOrder()) {
            known.insert(o->id);
            if (m_hidden.contains(o->id)) continue;
            const ObjectPtr shown = m_preview.value(o->id, o);
            p->save();
            if (m_lifted.contains(o->id)) p->setTransform(m_lift, true);
            p->setOpacity(m_faded.contains(o->id) ? 0.3 : 1);
            draw(*p, *shown);
            p->restore();
        }
        for (const auto& o : std::as_const(m_preview)) if (!known.contains(o->id)) draw(*p, *o);
    }
    if (m_live && !m_live->stroke.points.isEmpty()) {
        Object o;
        o.origin = m_live->origin;
        o.data = m_live->stroke;
        draw(*p, o);
    }
    p->restore();
    const QColor accent(0x2f, 0x6f, 0xed);
    if (m_frame) {
        p->save();
        p->translate(toScreen(m_frame->center));
        p->rotate(m_frame->rotation);
        const QSizeF s = m_frame->size * m_view.zoom;
        const QRectF r(-s.width() / 2, -s.height() / 2, s.width(), s.height());
        p->setPen(QPen(accent, 1.5));
        p->setBrush(Qt::NoBrush);
        p->drawRect(r);
        if (m_frame->handles) {
            p->setBrush(Qt::white);
            const double h = HandleSizePx / 2;
            for (double x : {r.left(), 0.0, r.right()}) for (double y : {r.top(), 0.0, r.bottom()})
                if (x != 0.0 || y != 0.0) p->drawRect(QRectF(x - h, y - h, 2 * h, 2 * h));
            p->drawEllipse(QPointF(0, r.top() - RotateHandleOffsetPx), h, h);
        }
        if (!m_frame->badge.isEmpty()) p->drawText(r.topRight() + QPointF(8, 0), m_frame->badge);
        p->restore();
    }
    if (m_marquee) {
        p->setPen(QPen(accent, 1));
        p->setBrush(QColor(0x2f, 0x6f, 0xed, 30));
        p->drawRect(QRectF(toScreen(m_marquee->topLeft()), toScreen(m_marquee->bottomRight())));
    }
    if (m_eraser) {
        p->setPen(QPen(Qt::darkGray, 1));
        p->setBrush(QColor(255, 255, 255, 120));
        p->drawEllipse(m_eraser->screen, m_eraser->radiusPx, m_eraser->radiusPx);
    }
}

void FakeCanvas::requestThumbnail(QSize max, std::function<void(QImage)> done) {
    QTimer::singleShot(0, this, [this, max, done = std::move(done)] {
        QRectF r = m_session ? m_session->document().contentBounds() : QRectF();
        if (r.isNull()) r = QRectF(0, 0, 640, 400);
        r.adjust(-32, -32, 32, 32);
        QImage i(r.size().scaled(max, Qt::KeepAspectRatio).toSize().expandedTo({1, 1}), QImage::Format_ARGB32_Premultiplied);
        i.fill(m_session ? m_session->document().style().background : 0xffffffff);
        QPainter p(&i);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(i.width() / r.width(), i.height() / r.height());
        p.translate(-r.topLeft());
        if (m_session) for (const auto& o : m_session->document().inOrder()) draw(p, *o);
        p.end();
        done(i);
    });
}

void installRender(Services& s) {
    FakeCanvas::services = &s;
    qmlRegisterType<FakeCanvas>("Whiteboard.Canvas", 1, 0, "WhiteboardCanvas");
}
}  // namespace wb
