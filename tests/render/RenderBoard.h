// A board in a window, with access to the real canvas, and boards that show every kind of object.
#pragma once
#include "CanvasItem.h"
#include "Grain.h"
#include "ImageCompare.h"
#include "TestBoard.h"
#include <QElapsedTimer>
#include <QPainter>
#include <QPainterPath>
#include <QTextDocument>
#include <cmath>

namespace wbtest {
inline wb::ObjectPtr put(QPointF c, decltype(wb::Object::data) d, double rotation = 0) {
    wb::Object o;
    o.origin = c; o.rotation = rotation; o.data = std::move(d);
    return wb::recentred(std::move(o));
}
inline wb::ObjectPtr wave(QPointF c, wb::Texture t, QRgb color, float thickness, double rotation = 0, double width = 240, double height = 24, int points = 90) {
    wb::StrokeData s{t, color, thickness, {}};
    for (int i = 0; i <= points; ++i) {
        const double f = double(i) / points;
        s.points << wb::InkPoint{float((f - 0.5) * width), float(std::sin(f * 9) * height), float(0.5 + 0.45 * std::sin(f * 5))};
    }
    return put(c, s, rotation);
}
// Every object type, ink texture, and rotation, inside about 1000 x 760 units around (0, 0).
inline wb::BoardSnapshot everything(wb::AssetMap& a, bool dark, wb::Pattern pattern = wb::Pattern::None) {
    using namespace wb;
    BoardSnapshot b;
    b.boardId = newId();
    b.style = {dark ? 0xff20242c : 0xffffffff, pattern, 32};
    const QRgb ink = dark ? 0xfff0f0f0 : 0xff202020, blue = dark ? 0xff80b0ff : 0xff1040a0, red = 0xffd03030;
    QVector<ObjectPtr>& v = b.objects;
    int row = 0;
    for (Texture t : {Texture::Pen, Texture::Ink, Texture::Pencil}) {
        const double y = -330 + 70.0 * row++;
        v << wave({-360, y}, t, ink, 3) << wave({-100, y}, t, blue, 14) << wave({150, y}, t, red, 6, 30, 160);
    }
    // text below highlighters that cross each other
    v << textBox({330, -330}, QStringLiteral("Highlighted words")) << textBox({330, -290}, QStringLiteral("\u0645\u0631\u062d\u0628\u0627 hello"), 26);
    v << wave({330, -330}, Texture::Highlighter, 0xffffe600, 22, 0, 200, 0) << wave({330, -310}, Texture::Highlighter, 0xffffe600, 22, 90, 100, 0)
      << wave({330, -290}, Texture::Highlighter, 0xff60e060, 22, 0, 200, 4);
    row = 0;
    for (Texture t : {Texture::Pen, Texture::Pencil, Texture::Highlighter}) {
        const double y = -90 + 90.0 * row++;
        const float w = t == Texture::Highlighter ? 14.f : 6.f;
        const QRgb c = t == Texture::Highlighter ? 0xffffa0d0 : blue;
        v << put({-420, y}, ShapeData{ShapeKind::Line, {{-50, -20}, {50, 20}}, true, true, t, c, w})
          << put({-290, y}, ShapeData{ShapeKind::Polygon, {{-50, 30}, {0, -30}, {50, 30}}, false, false, t, c, w}, 15)
          << put({-160, y}, ShapeData{ShapeKind::Ellipse, {{50, 28}}, false, false, t, c, w}, 30);
        FragmentData f;
        f.rings = {QPolygonF{{-50, -30}, {20, -30}, {50, 0}, {20, 30}, {-50, 30}, {-20, 0}}, QPolygonF{{-10, -10}, {15, -10}, {15, 10}, {-10, 10}}};
        f.texture = t; f.color = c; f.grainOffset = {12.5, 40};
        v << put({-20, y}, f) << put({110, y}, f, 50);
    }
    v << note({270, -80}, QStringLiteral("A sticky note")) << rotated(note({430, 60}, QStringLiteral("Turned")), 20, {430, 60});
    v << emoji({200, 90}) << rotated(emoji({290, 90}), 45, {290, 90}) << image({200, 170}, a, {96, 64}) << rotated(image({310, 190}, a, {96, 64}, 0xffc08030), 30, {310, 190});
    v << rotated(resized(pdfPage({-300, 270}, a), 0.25, 0.25, {-300, 270}, ThicknessPolicy::Never), 0, {}) << rotated(textBox({-100, 270}, QStringLiteral("Turned text"), 24), -30, {-100, 270});
    v << put({60, 280}, StrokeData{Texture::Pen, red, 12, {{0, 0, 0.5f}}}) << put({100, 280}, StrokeData{Texture::Pencil, blue, 30, {{0, 0, 0.7f}}});
    v << put({180, 290}, StrokeData{Texture::Pen, ink, 10, {{-30, -30, 0.5f}, {30, 0, 0.5f}, {-30, 5, 0.5f}, {-30, 40, 0.8f}}});   // sharp corners
    if (dark) for (auto& o : v) if (o->type() == ObjectType::TextBox) o = recolored(o, ink);
    QByteArray z;
    for (auto& o : v) { Object q = *o; q.id = newId(); q.z = z = Document::zBetween(z, {}); q.created = q.modified = 1766620800000; q.revision = 1; o = makeObject(std::move(q)); }
    return b;
}
inline wb::Canvas& real(TestBoard& b) { return *static_cast<wb::Canvas*>(b.canvas->item()); }

// The same picture drawn independently: outlines filled by QPainter, grain calculated for every pixel.
inline QImage painted(TestBoard& b, bool withText = true) {
    using namespace wb;
    const double ratio = b.view.effectiveDevicePixelRatio(), zoom = b.canvas->view().zoom * ratio;
    QImage out(b.view.size() * ratio, QImage::Format_ARGB32_Premultiplied);
    const BoardStyle style = b.doc().style();
    out.fill(style.background);
    const QPointF c = b.canvas->view().center;
    const QTransform view(zoom, 0, 0, zoom, out.width() / 2.0 - c.x() * zoom, out.height() / 2.0 - c.y() * zoom);
    for (const auto& o : b.doc().inOrder()) {
        const QTransform t = worldTransform(*o) * view;
        QPainter p(&out);
        p.setRenderHint(QPainter::Antialiasing);
        p.setTransform(t);
        if (!isInk(o->type())) {
            if (const auto* n = o->as<NoteData>()) {
                const QRectF paper({-n->size.width() / 2, -n->size.height() / 2}, n->size), dark = paper.translated(0, 3);
                QImage layer(out.size(), QImage::Format_ARGB32_Premultiplied);
                layer.fill(0);
                const QTransform back = t.inverted();
                const QRect area = t.mapRect(dark.adjusted(-9, -9, 9, 9)).toAlignedRect().intersected(layer.rect());
                for (int y = area.top(); y <= area.bottom(); ++y) for (int x = area.left(); x <= area.right(); ++x) {
                    const QPointF q = back.map(QPointF(x + 0.5, y + 0.5));
                    const double dx = std::max({dark.left() - q.x(), q.x() - dark.right(), 0.0}), dy = std::max({dark.top() - q.y(), q.y() - dark.bottom(), 0.0});
                    layer.setPixel(x, y, qRgba(0, 0, 0, qRound(255 * 0.22 * std::max(0.0, 1 - std::hypot(dx, dy) / 8))));
                }
                p.resetTransform();
                p.drawImage(0, 0, layer);
                p.setTransform(t);
                p.fillRect(paper, QColor(n->fill));
            }
            if (o->type() == ObjectType::Note || o->type() == ObjectType::TextBox) {
                if (!withText) continue;
                p.translate(b.services.text->topLeft(*o));
                p.scale(b.services.text->textScale(*o), b.services.text->textScale(*o));
                b.services.text->layout(*o)->drawContents(&p);
            } else b.services.content->paint(p, *o, b.session->assets());
            continue;
        }
        Texture texture = Texture::Pen;
        QColor color;
        QPointF offset;
        std::visit([&](const auto& d) { if constexpr (requires { d.texture; }) { texture = d.texture; color = QColor(d.color); } if constexpr (requires { d.grainOffset; }) offset = d.grainOffset; }, o->data);
        QPainterPath path;
        const auto* line = o->as<StrokeData>();
        if (line && texture == Texture::Highlighter) {   // flat ends, which the outline of the stand-in for ink does not have
            QPolygonF side, other;
            for (const auto& k : b.services.ink->ribbon(*line, 0.02).points) {
                side << k.center + k.normal.toPointF() * k.halfWidth;
                other.prepend(k.center - k.normal.toPointF() * k.halfWidth);
            }
            path.addPolygon(side + other); path.closeSubpath();
            path.setFillRule(Qt::WindingFill);
        } else for (const auto& r : b.services.ink->outline(*o, 0.02)) { path.addPolygon(r); path.closeSubpath(); }
        if (texture != Texture::Pencil) {
            if (texture == Texture::Highlighter) color = QColor(highlighterOn(color.rgb(), isDark(style.background)));
            if (texture == Texture::Highlighter) p.setCompositionMode(isDark(style.background) ? QPainter::CompositionMode_Lighten : QPainter::CompositionMode_Darken);
            p.fillPath(path, color);
            continue;
        }
        QImage layer(out.size(), QImage::Format_ARGB32_Premultiplied);
        layer.fill(0);
        { QPainter q(&layer); q.setRenderHint(QPainter::Antialiasing); q.setTransform(t); q.fillPath(path, color); }
        const QTransform back = t.inverted();
        const auto* s = o->as<StrokeData>();
        const int fine = zoom < 1 ? 5 : 1;               // samples per pixel, for grain finer than a pixel
        const QRect area = t.mapRect(localBounds(*o)).toAlignedRect().intersected(layer.rect());
        for (int y = area.top(); y <= area.bottom(); ++y) for (int x = area.left(); x <= area.right(); ++x) {
            QRgb& px = reinterpret_cast<QRgb*>(layer.scanLine(y))[x];
            if (!qAlpha(px)) continue;
            float pressure = 0.5f;
            const QPointF at = back.map(QPointF(x + 0.5, y + 0.5));
            if (s) {
                double least = INFINITY;
                for (const auto& k : s->points) { const double l = std::hypot(k.x - at.x(), k.y - at.y()); if (l < least) { least = l; pressure = k.pressure; } }
            }
            float g = 0;
            for (int j = 0; j < fine; ++j) for (int i = 0; i < fine; ++i) g += grain(back.map(QPointF(x + (i + 0.5) / fine, y + (j + 0.5) / fine)) + offset, pressure);
            g /= float(fine * fine);
            px = qRgba(int(qRed(px) * g), int(qGreen(px) * g), int(qBlue(px) * g), int(qAlpha(px) * g));
        }
        p.resetTransform();
        p.drawImage(0, 0, layer);
    }
    return out;
}
// Waits until the canvas has finished building, then takes a picture.
inline QImage finished(TestBoard& b) {
    for (int i = 0; i < 400; ++i) {
        const QImage g = b.grab();
        if (real(b).settled()) { b.grab(); if (real(b).settled()) return b.grab(); }
        QTest::qWait(5);
    }
    qWarning("the canvas does not come to rest");
    return b.grab();
}
}  // namespace wbtest
