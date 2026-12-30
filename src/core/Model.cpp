#include "Model.h"
#include <QDateTime>
#include <QLineF>
#include <QMutex>
#include <QRandomGenerator>
#include <QtMath>
#include <cmath>

namespace wb {
namespace {

template <class... Ts> struct Overload : Ts... { using Ts::operator()...; };
template <class... Ts> Overload(Ts...) -> Overload<Ts...>;

QRectF centredRect(QSizeF s) { return {-s.width() / 2, -s.height() / 2, s.width(), s.height()}; }

struct Extent {   // like QRectF, but keeps lines without width or height
    double x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
    void add(double x, double y) {
        x0 = std::min(x0, x); y0 = std::min(y0, y); x1 = std::max(x1, x); y1 = std::max(y1, y);
    }
    bool valid() const { return x0 <= x1; }
    QRectF rect() const { return valid() ? QRectF(x0, y0, x1 - x0, y1 - y0) : QRectF(); }
};

QRectF dataRect(const Object& o) {   // without line thickness
    return std::visit(Overload{
        [](const StrokeData& s) { Extent e; for (const auto& p : s.points) e.add(p.x, p.y); return e.rect(); },
        [](const ShapeData& s) {
            if (s.kind == ShapeKind::Ellipse) {
                const QPointF r = s.vertices.isEmpty() ? QPointF() : s.vertices.first();
                return QRectF(-r.x(), -r.y(), 2 * r.x(), 2 * r.y());
            }
            Extent e; for (const auto& p : s.vertices) e.add(p.x(), p.y()); return e.rect();
        },
        [](const FragmentData& f) {
            Extent e; for (const auto& r : f.rings) for (const auto& p : r) e.add(p.x(), p.y()); return e.rect();
        },
        [](const TextBoxData& t) { return centredRect({t.width, t.height}); },
        [](const NoteData& n) { return centredRect(n.size); },
        [](const EmojiData& e) { return centredRect({e.size, e.size}); },
        [](const ImageData& i) { return centredRect(i.size); },
        [](const PdfPageData& p) { return centredRect(p.size); }}, o.data);
}

QPointF turn(QPointF p, double degrees) {
    const double r = qDegreesToRadians(degrees), c = std::cos(r), s = std::sin(r);
    return {p.x() * c - p.y() * s, p.x() * s + p.y() * c};
}

double normalAngle(double a) {
    a = std::fmod(a, 360.0);
    return a < 0 ? a + 360 : a;
}

double limitScale(double s, double length) {   // no flipping, not below the minimum size
    if (!std::isfinite(s)) return 1;
    s = std::max(s, 1e-6);
    if (length <= 0) return s;
    return std::max(s, std::min(MinObjectSize, length) / length);
}

template <class T> ObjectPtr share(T&& o) { return std::make_shared<const Object>(std::forward<T>(o)); }

}  // namespace

ObjectId newId() {
    static QMutex mutex;
    static quint64 lastMs = 0;
    static quint32 counter = 0;
    const QMutexLocker lock(&mutex);
    quint64 ms = quint64(QDateTime::currentMSecsSinceEpoch());
    if (ms <= lastMs) { ms = lastMs; if (++counter > 0xfff) { ms = ++lastMs; counter = 0; } }
    else { lastMs = ms; counter = QRandomGenerator::global()->bounded(0x400); }
    quint64 low = QRandomGenerator::system()->generate64();
    uchar b[16];
    for (int i = 0; i < 6; ++i) b[i] = uchar(ms >> (40 - 8 * i));
    b[6] = uchar(0x70 | (counter >> 8));
    b[7] = uchar(counter);
    for (int i = 0; i < 8; ++i) b[8 + i] = uchar(low >> (56 - 8 * i));
    b[8] = uchar(0x80 | (b[8] & 0x3f));
    return QUuid::fromRfc4122(QByteArrayView(b, 16));
}

ObjectPtr makeObject(Object o) {
    if (o.id.isNull()) o.id = newId();
    return share(std::move(o));
}

QTransform worldTransform(const Object& o) {
    QTransform t;
    t.translate(o.origin.x(), o.origin.y());
    t.rotate(o.rotation);
    return t;
}

double maxWidthFactor(Texture t) {
    switch (t) {
    case Texture::Pen: return 1.4;
    case Texture::Ink: return 1.8;
    case Texture::Pencil: return 1.3;
    case Texture::Highlighter: return 1.0;
    }
    return 1.8;
}

QRgb highlighterOn(QRgb c, bool darkBoard) {
    if (!darkBoard) return c;
    const double r = qRed(c) / 255.0, g = qGreen(c) / 255.0, b = qBlue(c) / 255.0;
    const double k = std::min(1.0, std::sqrt(0.15 / std::max(1e-6, 0.2126 * r * r + 0.7152 * g * g + 0.0722 * b * b)));   // about 4.5 : 1 to white
    return qRgba(qRound(r * k * 255), qRound(g * k * 255), qRound(b * k * 255), qAlpha(c));
}
bool isDark(QRgb c) { return qRed(c) * 0.299 + qGreen(c) * 0.587 + qBlue(c) * 0.114 < 128; }
double patternOpacity(const BoardStyle& s) {
    if (s.opacity > 0) return std::min(1.0, double(s.opacity));
    return (isDark(s.background) ? 50 : 40) / 255.0 * (s.pattern == Pattern::Dots ? 1.6 : 1);   // small dots need more than lines
}

QRectF localBounds(const Object& o) {
    QRectF r = dataRect(o);
    if (const auto* s = o.as<StrokeData>()) {
        // Flat highlighter ends can reach sideways by half the thickness, corners by a little more.
        const double m = s->thickness * maxWidthFactor(s->texture) * 0.5 * (s->texture == Texture::Highlighter ? 1.42 : 1);
        r.adjust(-m, -m, m, m);
    } else if (const auto* h = o.as<ShapeData>()) {
        const double m = h->thickness * (h->kind == ShapeKind::Polygon ? 1.0 : 0.5);
        r.adjust(-m, -m, m, m);
        for (const auto& head : arrowHeads(*h)) r = r.united(head.boundingRect());
    }
    return r;
}

QRectF worldBounds(const Object& o) {
    const QRectF r = localBounds(o);
    if (o.rotation == 0) return r.translated(o.origin);
    return worldTransform(o).mapRect(r);
}

bool isInk(ObjectType t) {
    return t == ObjectType::Stroke || t == ObjectType::Shape || t == ObjectType::InkFragment;
}

bool isErasable(ObjectType t, EraseMode m) {
    if (t == ObjectType::Image || t == ObjectType::PdfPage) return false;
    return m == EraseMode::Object || isInk(t);
}

QVector<QPolygonF> arrowHeads(const ShapeData& s) {
    QVector<QPolygonF> out;
    if (s.kind != ShapeKind::Line || s.vertices.size() < 2) return out;
    const auto head = [&](QPointF tip, QPointF from) {
        QPointF d = tip - from;
        const double len = std::hypot(d.x(), d.y());
        if (len < 1e-6) return;
        d /= len;
        // Two short lines as in OneNote: 10 pt long, one across for every two along, with round ends.
        const double w = s.thickness * 0.5, size = std::min(std::max(40.0 / 3, 3.5 * s.thickness), len * 0.6 + w);
        const QPointF n(-d.y(), d.x());
        const double angle = std::atan2(0.5, 1.0), c = std::cos(angle), sn = std::sin(angle);
        const auto at = [&](double along, double side) { return tip + d * along + n * side; };
        const auto arc = [&](QPolygonF& p, QPointF centre, double from, double to) {   // angles from d towards n
            constexpr int Steps = 12;
            for (int i = 0; i <= Steps; ++i) {
                const double a = from + (to - from) * i / Steps;
                p << centre + (d * std::cos(a) + n * std::sin(a)) * w;
            }
        };
        QPolygonF p{at(w, 0)};
        arc(p, tip, 0.1, M_PI / 2 - angle);
        arc(p, at(-size * c, size * sn), M_PI / 2 - angle, 3 * M_PI / 2 - angle);
        p << at(-w / sn, 0);                                            // the inner corner
        arc(p, at(-size * c, -size * sn), M_PI / 2 + angle, 3 * M_PI / 2 + angle);
        arc(p, tip, 3 * M_PI / 2 + angle, 2 * M_PI - 0.1);
        out << p;
    };
    if (s.headEnd) head(s.vertices.at(1), s.vertices.at(0));
    if (s.headStart) head(s.vertices.at(0), s.vertices.at(1));
    return out;
}

ObjectPtr recentred(Object o) {
    const QPointF c = dataRect(o).center();
    if (auto* s = std::get_if<StrokeData>(&o.data)) {
        for (auto& p : s->points) { p.x = float(p.x - c.x()); p.y = float(p.y - c.y()); }
        s->grainOffset += c;
    } else if (auto* h = std::get_if<ShapeData>(&o.data)) {
        if (h->kind == ShapeKind::Ellipse) return makeObject(std::move(o));
        for (auto& p : h->vertices) p -= c;
    } else if (auto* f = std::get_if<FragmentData>(&o.data)) {
        for (auto& r : f->rings) r.translate(-c);
        f->grainOffset += c;
    } else {
        return makeObject(std::move(o));
    }
    o.origin += turn(c, o.rotation);
    return makeObject(std::move(o));
}

ObjectPtr moved(const ObjectPtr& p, QPointF delta) {
    if (delta.isNull()) return p;
    Object o = *p;
    o.origin += delta;
    return share(std::move(o));
}

ObjectPtr rotated(const ObjectPtr& p, double degrees, QPointF pivot) {
    if (degrees == 0) return p;
    Object o = *p;
    o.origin = pivot + turn(o.origin - pivot, degrees);
    o.rotation = normalAngle(o.rotation + degrees);
    return share(std::move(o));
}

ObjectPtr resized(const ObjectPtr& p, double sx, double sy, QPointF pivot, ThicknessPolicy policy) {
    Object o = *p;
    const QRectF r = dataRect(o);
    sx = limitScale(sx, r.width());
    sy = limitScale(sy, r.height());
    const double mean = std::sqrt(sx * sy);
    const auto scaleRuns = [](QVector<TextRun>& runs, double f) {
        for (auto& t : runs) t.size = float(std::clamp(double(t.size) * f, 1.0, 10000.0));
    };
    const auto thick = [&](float t, bool handwriting) {
        const bool scale = policy == ThicknessPolicy::Everything ||
                           (policy == ThicknessPolicy::HandwritingOnly && handwriting);
        return scale ? float(std::clamp(t * mean, 0.05, 10000.0)) : t;
    };
    std::visit(Overload{
        [&](StrokeData& s) {
            for (auto& q : s.points) { q.x = float(q.x * sx); q.y = float(q.y * sy); }
            s.thickness = thick(s.thickness, true);
        },
        [&](ShapeData& s) {
            for (auto& v : s.vertices) v = {v.x() * sx, v.y() * sy};
            s.thickness = thick(s.thickness, false);
        },
        [&](FragmentData& f) {   // an outline has no separate thickness, so it always scales
            for (auto& ring : f.rings) for (auto& v : ring) v = {v.x() * sx, v.y() * sy};
        },
        [&](TextBoxData& t) {
            if (sx == 1.0 && sy != 1.0) { sy = 1; return; }          // height follows the text
            t.width = float(t.width * sx);
            if (sy != 1.0) { scaleRuns(t.runs, sy); t.height = float(t.height * sy); }
            else t.autoWidth = false;
        },
        [&](NoteData& n) {
            n.size = {n.size.width() * sx, n.size.height() * sy};
            scaleRuns(n.runs, mean);
        },
        [&](EmojiData& e) { e.size = float(e.size * mean); sx = sy = mean; },
        [&](ImageData& i) { i.size = {i.size.width() * sx, i.size.height() * sy}; },
        [&](PdfPageData& d) { d.size = {d.size.width() * sx, d.size.height() * sy}; }}, o.data);
    const QPointF rel = turn(o.origin - pivot, -o.rotation);
    o.origin = pivot + turn({rel.x() * sx, rel.y() * sy}, o.rotation);
    return share(std::move(o));
}

ObjectPtr recolored(const ObjectPtr& p, QRgb color) {
    color |= 0xff000000;
    Object o = *p;
    const bool ok = std::visit(Overload{
        [&](StrokeData& s) { s.color = color; return true; },
        [&](ShapeData& s) { s.color = color; return true; },
        [&](FragmentData& f) { f.color = color; return true; },
        [&](TextBoxData& t) { for (auto& r : t.runs) r.color = color; return true; },
        [&](NoteData& n) { for (auto& r : n.runs) r.color = color; return true; },
        [](auto&) { return false; }}, o.data);
    return ok ? share(std::move(o)) : p;
}

}  // namespace wb
