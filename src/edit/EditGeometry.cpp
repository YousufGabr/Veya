#include "EditGeometry.h"
#include <QLineF>
#include <QTextDocument>
#include <algorithm>
#include <cmath>

namespace wb::edit {
namespace {

struct Extent {                // unlike QRectF, keeps areas without width or height when joined
    double x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
    void add(double x, double y) { x0 = std::min(x0, x); y0 = std::min(y0, y); x1 = std::max(x1, x); y1 = std::max(y1, y); }
    void add(const QRectF& r) { add(r.left(), r.top()); add(r.right(), r.bottom()); }
    QRectF rect() const { return x0 <= x1 ? QRectF(x0, y0, x1 - x0, y1 - y0) : QRectF(); }
};

bool isPicture(const Object& o) { return o.type() == ObjectType::Image || o.type() == ObjectType::PdfPage; }

double leastScale(double length) { return length > 0 ? std::min(MinObjectSize, length) / length : 0; }

double rectDistance(const QRectF& r, QPointF p) {
    return std::hypot(std::max({r.left() - p.x(), 0.0, p.x() - r.right()}), std::max({r.top() - p.y(), 0.0, p.y() - r.bottom()}));
}

double clippedShare(QPointF a, QPointF b, const QRectF& r) {   // how much of a segment is inside
    double t0 = 0, t1 = 1;
    const auto clip = [&](double from, double step, double lo, double hi) {
        if (step == 0) { if (from < lo || from > hi) t1 = -1; return; }
        double u = (lo - from) / step, v = (hi - from) / step;
        if (u > v) std::swap(u, v);
        t0 = std::max(t0, u); t1 = std::min(t1, v);
    };
    clip(a.x(), b.x() - a.x(), r.left(), r.right());
    clip(a.y(), b.y() - a.y(), r.top(), r.bottom());
    return std::max(0.0, t1 - t0);
}

double area(const QPolygonF& p) {
    double sum = 0;
    for (qsizetype i = 0; i < p.size(); ++i) {
        const QPointF a = p[i] - p[0], b = p[(i + 1) % p.size()] - p[0];
        sum += a.x() * b.y() - a.y() * b.x();
    }
    return std::abs(sum) / 2;
}
QPolygonF clipped(QPolygonF p, const QRectF& r) {              // convex polygon against a rectangle
    const auto side = [&](auto distance) {                     // keeps where distance >= 0
        QPolygonF out;
        for (qsizetype i = 0; i < p.size(); ++i) {
            const QPointF a = p[i], b = p[(i + 1) % p.size()];
            const double da = distance(a), db = distance(b);
            if (da >= 0) out << a;
            if ((da >= 0) != (db >= 0)) out << a + (b - a) * (da / (da - db));
        }
        p = out;
    };
    side([&](QPointF q) { return q.x() - r.left(); });
    side([&](QPointF q) { return r.right() - q.x(); });
    side([&](QPointF q) { return q.y() - r.top(); });
    side([&](QPointF q) { return r.bottom() - q.y(); });
    return p;
}

}  // namespace

QPointF turned(QPointF p, double degrees) {
    if (degrees == 0) return p;
    const double r = qDegreesToRadians(degrees), c = std::cos(r), s = std::sin(r);
    return {p.x() * c - p.y() * s, p.x() * s + p.y() * c};
}

QRectF coreBounds(const Object& o) {
    Extent e;
    if (const auto* s = o.as<StrokeData>()) { for (const auto& p : s->points) e.add(p.x, p.y); return e.rect(); }
    if (const auto* h = o.as<ShapeData>()) {
        if (h->kind == ShapeKind::Ellipse) {
            const QPointF r = h->vertices.value(0);
            return {-r.x(), -r.y(), 2 * r.x(), 2 * r.y()};
        }
        for (const auto& p : h->vertices) e.add(p.x(), p.y());
        return e.rect();
    }
    return localBounds(o);
}

SelectionFrame boxOf(const QVector<ObjectPtr>& objects) {
    if (objects.size() == 1) {
        const Object& o = *objects.first();
        const QRectF r = localBounds(o);
        return {o.origin + turned(r.center(), o.rotation), r.size(), o.rotation, true, {}};
    }
    Extent e;
    for (const auto& o : objects) e.add(worldBounds(*o));
    return {e.rect().center(), e.rect().size(), 0, true, {}};
}

bool isLine(const Object& o) {
    const auto* s = o.as<ShapeData>();
    return s && s->kind == ShapeKind::Line && s->vertices.size() == 2;
}
std::pair<QPointF, QPointF> lineEnds(const Object& o) {
    const auto& v = o.as<ShapeData>()->vertices;
    return {o.origin + turned(v[0], o.rotation), o.origin + turned(v[1], o.rotation)};
}
ObjectPtr withEnds(const ObjectPtr& line, QPointF from, QPointF to) {
    Object o = *line;
    const QPointF half = turned((to - from) / 2, -o.rotation);
    std::get<ShapeData>(o.data).vertices = {-half, half};
    o.origin = (from + to) / 2;
    return makeObject(std::move(o));
}

SelectionFrame frameOf(const QVector<ObjectPtr>& objects) {
    if (objects.size() != 1 || !isLine(*objects.first())) return boxOf(objects);
    const auto [a, b] = lineEnds(*objects.first());
    const QPointF d = b - a;
    double angle = d.isNull() ? 0 : qRadiansToDegrees(std::atan2(d.y(), d.x()));
    if (angle > 90) angle -= 180;              // the rotation handle is always on the upper side
    else if (angle <= -90) angle += 180;
    SelectionFrame f{(a + b) / 2, {std::hypot(d.x(), d.y()), double(objects.first()->as<ShapeData>()->thickness)}, angle, true, {}};
    f.line = true;
    return f;
}

QPointF inFrameAxes(const SelectionFrame& f, QPointF board) { return turned(board - f.center, -f.rotation); }

bool contains(const SelectionFrame& f, QPointF board) {
    const QPointF p = inFrameAxes(f, board);
    return std::abs(p.x()) <= f.size.width() / 2 && std::abs(p.y()) <= f.size.height() / 2;
}

std::optional<Handle> handleAt(const SelectionFrame& f, const ICanvas& canvas, QPointF screen) {
    if (!f.handles) return {};
    const double zoom = canvas.view().zoom, reach = HandleClickPx / 2;
    const double half[2] = {f.size.width() * zoom / 2, f.size.height() * zoom / 2};
    const QPointF q = turned(screen - canvas.toScreen(f.center), -f.rotation);
    const double p[2] = {q.x(), q.y()};
    if (std::hypot(p[0], p[1] + half[1] + RotateHandleOffsetPx) <= reach + 2) return Handle{};
    // On a small frame the handles would cover everything, so inside it they reach less far.
    const auto near = [&](int axis, int side) {
        const double d = p[axis] - side * half[axis];
        return std::abs(d) <= (d * side > 0 ? reach : std::min(reach, half[axis] / 2));
    };
    if (f.line) {                              // the closer end
        const int end = p[0] < 0 ? -1 : 1;
        return near(0, end) && std::abs(p[1]) <= reach ? std::optional(Handle{end, 0}) : std::nullopt;
    }
    std::optional<Handle> best;
    double bestDistance = INFINITY;
    for (const Handle h : {Handle{-1, -1}, {1, -1}, {1, 1}, {-1, 1}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
        if ((h.y == 0 && 2 * half[0] < HandleClickPx) || (h.x == 0 && 2 * half[1] < HandleClickPx)) continue;
        if (!near(0, h.x) || !near(1, h.y)) continue;
        const double d = std::hypot(p[0] - h.x * half[0], p[1] - h.y * half[1]);
        if (d < bestDistance) { bestDistance = d; best = h; }
    }
    return best;
}

bool touches(const Object& o, const IInkGeometry& ink, QPointF board, double tolerance) {
    if (isInk(o.type())) return ink.hit(o, board, tolerance);
    return rectDistance(localBounds(o), turned(board - o.origin, -o.rotation)) <= tolerance;
}

ObjectPtr topmost(const Document& doc, const IInkGeometry& ink, QPointF board, double tolerance) {
    const auto v = doc.query(QRectF(board, QSizeF()).adjusted(-tolerance, -tolerance, tolerance, tolerance));
    for (auto it = v.crbegin(); it != v.crend(); ++it) if (touches(**it, ink, board, tolerance)) return *it;
    return nullptr;
}

double shareInside(const Object& o, const QRectF& r) {
    QVector<QPointF> line;     // lines are judged by their length, everything else by its area
    if (const auto* s = o.as<StrokeData>()) for (const auto& p : s->points) line << QPointF(p.x, p.y);
    else if (const auto* h = o.as<ShapeData>(); h && h->kind == ShapeKind::Line) line = h->vertices;
    if (line.isEmpty()) {
        const QRectF b = localBounds(o);
        QPolygonF p{b.topLeft(), b.topRight(), b.bottomRight(), b.bottomLeft()};
        for (auto& q : p) q = o.origin + turned(q, o.rotation);
        const double all = area(p);
        return all > 0 ? area(clipped(p, r)) / all : 0;
    }
    double inside = 0, all = 0;
    QPointF last = o.origin + turned(line.first(), o.rotation);
    const bool first = clippedShare(last, last, r) > 0;
    for (qsizetype i = 1; i < line.size(); ++i) {
        const QPointF p = o.origin + turned(line[i], o.rotation);
        const double l = std::hypot(p.x() - last.x(), p.y() - last.y());
        all += l;
        if (l > 0) inside += l * clippedShare(last, p, r);
        last = p;
    }
    return all > 0 ? inside / all : first ? 1 : 0;
}

double shareInside(const Object& o, const QPolygonF& area) {
    const auto in = [&](QPointF p) { return area.containsPoint(p, Qt::WindingFill); };
    const QTransform t = worldTransform(o);
    QVector<QPointF> line;     // as above: lines by their length, everything else by its area
    if (const auto* s = o.as<StrokeData>()) for (const auto& p : s->points) line << t.map(QPointF(p.x, p.y));
    else if (isLine(o)) for (const QPointF p : o.as<ShapeData>()->vertices) line << t.map(p);
    int inside = 0;
    if (line.isEmpty()) {
        constexpr int Grid = 9;
        const QRectF b = localBounds(o);
        for (int y = 0; y < Grid; ++y) for (int x = 0; x < Grid; ++x)
            inside += in(t.map(QPointF(b.left() + (x + 0.5) / Grid * b.width(), b.top() + (y + 0.5) / Grid * b.height())));
        return double(inside) / (Grid * Grid);
    }
    constexpr int Samples = 64;
    double all = 0;
    for (qsizetype i = 1; i < line.size(); ++i) all += QLineF(line[i - 1], line[i]).length();
    if (!(all > 0)) return in(line.first());
    double at = 0;
    int k = 0;
    for (qsizetype i = 1; i < line.size() && k < Samples; ++i) {
        const double l = QLineF(line[i - 1], line[i]).length();
        for (double next; k < Samples && (next = (k + 0.5) / Samples * all) <= at + l; ++k) inside += in(line[i - 1] + (line[i] - line[i - 1]) * (l > 0 ? (next - at) / l : 0));
        at += l;
    }
    return double(inside) / std::max(k, 1);
}

// ---- resizing

Resizer::Resizer(QVector<ObjectPtr> objects, SelectionFrame frame, ThicknessPolicy policy, const ITextLayout* text)
    : m_frame(std::move(frame)), m_policy(policy), m_text(text) {
    const bool single = objects.size() == 1;
    double lo[2] = {INFINITY, INFINITY}, hi[2] = {-INFINITY, -INFINITY};
    m_items.reserve(objects.size());
    for (const auto& o : objects) {
        const auto relative = [&](const QRectF& local) {
            if (single || o->rotation == 0) return local;
            QTransform t;
            t.rotate(o->rotation);
            return t.mapRect(local);
        };
        const QRectF own = coreBounds(*o), core = relative(own), full = relative(localBounds(*o));
        Item i{o, turned(o->origin - m_frame.center, -m_frame.rotation),
               {core.left(), core.top()}, {core.right(), core.bottom()},
               {leastScale(own.width()), leastScale(own.height())},
               {core.left() - full.left(), core.top() - full.top()},
               {full.right() - core.right(), full.bottom() - core.bottom()}, false, o->type() == ObjectType::Emoji};
        i.thick = (o->type() == ObjectType::Stroke && m_policy != ThicknessPolicy::Never) ||
                  (o->type() == ObjectType::Shape && m_policy == ThicknessPolicy::Everything);
        const double c[2] = {i.centre.x(), i.centre.y()};
        for (int a : {0, 1}) { lo[a] = std::min(lo[a], c[a] + i.lo[a]); hi[a] = std::max(hi[a], c[a] + i.hi[a]); }
        m_heads = m_heads || (o->as<ShapeData>() && !arrowHeads(*o->as<ShapeData>()).isEmpty());
        m_items << i;
    }
    for (int a : {0, 1}) m_flat[a] = !(hi[a] - lo[a] > 1e-3);
}

double Resizer::extent(int axis, double sx, double sy) const {
    const double s = axis ? sy : sx, mean = std::sqrt(sx * sy);
    double lo = INFINITY, hi = -INFINITY;
    for (const Item& i : m_items) {
        const double c = (axis ? i.centre.y() : i.centre.x()) * s, k = i.square ? mean : s, t = i.thick ? mean : 1;
        lo = std::min(lo, c + i.lo[axis] * k - i.marginLo[axis] * t);
        hi = std::max(hi, c + i.hi[axis] * k + i.marginHi[axis] * t);
    }
    return hi - lo;
}

double Resizer::least(int axis) const {
    double lo = INFINITY, hi = -INFINITY;
    for (const Item& i : m_items) {
        const double c = axis ? i.centre.y() : i.centre.x();
        lo = std::min(lo, c + i.lo[axis]); hi = std::max(hi, c + i.hi[axis]);
    }
    return leastScale(hi - lo);
}

// The scale that gives the frame the wanted size. Growing sizes make this a simple search for a zero.
double Resizer::solve(int axis, double target, bool uniform, double other) const {
    const double size = axis ? m_frame.size.height() : m_frame.size.width();
    const double low = std::max(least(axis), 1e-6), high = 1e6;
    if (size <= 0) return 1;
    const auto miss = [&](double s) { return (uniform ? extent(axis, s, s) : axis ? extent(1, other, s) : extent(0, s, other)) - target; };
    double a = 1, fa = miss(1), b = std::clamp(target / size, low, high), fb = miss(b);
    for (int k = 0; k < 20 && std::abs(fb) > 1e-7 * (1 + target) && a != b && fa != fb; ++k) {
        const double next = std::clamp(b - fb * (b - a) / (fb - fa), low, high);
        a = b; fa = fb;
        b = next; fb = miss(b);
    }
    return b;
}

ObjectPtr Resizer::scaled(const Item& i, double sx, double sy, bool uniform) const {
    const ObjectPtr& p = i.object;
    const Object& o = *p;
    const auto& least = i.least;
    if (isInk(o.type())) {
        if (sx >= least[0] && sy >= least[1]) return resized(p, sx, sy, o.origin, m_policy);
        // resized() would stop each stroke at the minimum size by itself, which distorts small handwriting.
        // The minimum is applied to the whole selection instead.
        Object n = o;
        const double mean = std::sqrt(sx * sy);
        const auto thick = [&](float& t) { t = float(std::clamp(t * mean, 0.05, 10000.0)); };
        if (auto* s = std::get_if<StrokeData>(&n.data)) {
            for (auto& q : s->points) { q.x = float(q.x * sx); q.y = float(q.y * sy); }
            if (m_policy != ThicknessPolicy::Never) thick(s->thickness);
        } else if (auto* h = std::get_if<ShapeData>(&n.data)) {
            for (auto& v : h->vertices) v = {v.x() * sx, v.y() * sy};
            if (m_policy == ThicknessPolicy::Everything) thick(h->thickness);
        } else if (auto* f = std::get_if<FragmentData>(&n.data)) {
            for (auto& ring : f->rings) for (auto& v : ring) v = {v.x() * sx, v.y() * sy};
        }
        return makeObject(std::move(n));
    }
    if (uniform) {             // one limit for both directions, or small pictures would lose their proportions
        const double s = std::max({sx, least[0], least[1]});
        return resized(p, s, s, o.origin, m_policy);
    }
    ObjectPtr n = resized(p, sx, sy, o.origin, m_policy);
    if (o.type() == ObjectType::TextBox && sx != 1 && m_text) {   // the text may wrap differently now
        const double h = m_text->layout(*n)->size().height() * m_text->textScale(*n);
        if (std::isfinite(h) && h > 0) {
            Object t = *n;
            std::get<TextBoxData>(t.data).height = float(h);
            n = makeObject(std::move(t));
        }
    }
    return n;
}

Resizer::Out Resizer::apply(double sx, double sy, bool uniform, QPointF anchor) const {
    const QPointF a((anchor.x() - 0.5) * m_frame.size.width(), (anchor.y() - 0.5) * m_frame.size.height());
    const bool single = m_items.size() == 1;
    QVector<Object> made;
    QVector<QPointF> centres;
    made.reserve(m_items.size()); centres.reserve(m_items.size());
    Extent e;
    for (const Item& i : m_items) {
        made << *scaled(i, sx, sy, uniform);
        const QPointF c(a.x() + (i.centre.x() - a.x()) * sx, a.y() + (i.centre.y() - a.y()) * sy);
        centres << c;
        made.last().origin = {};
        e.add((single ? localBounds(made.last()) : worldBounds(made.last())).translated(c));
    }
    // Line thickness that does not grow with the objects would move the fixed side a little.
    const QRectF r = e.rect();
    const QPointF shift = a - QPointF(r.left() + anchor.x() * r.width(), r.top() + anchor.y() * r.height());
    Out out;
    out.objects.reserve(made.size());
    for (qsizetype i = 0; i < made.size(); ++i) {
        made[i].origin = m_frame.center + turned(centres[i] + shift, m_frame.rotation);
        out.objects << makeObject(std::move(made[i]));
    }
    out.frame = {m_frame.center + turned(r.center() + shift, m_frame.rotation), r.size(), m_frame.rotation, m_frame.handles, {}};
    return out;
}

Resizer::Out Resizer::drag(Handle h, QPointF p, bool shift) const {
    const double w = m_frame.size.width(), hgt = m_frame.size.height();
    const auto limit = [](double v, double now) { return std::clamp(v, std::min(MinObjectSize, now), std::max(MaxObjectSize, now)); };
    const double tw = h.x ? limit(h.x * p.x() + w / 2, w) : w, th = h.y ? limit(h.y * p.y() + hgt / 2, hgt) : hgt;

    const bool single = m_items.size() == 1;
    const bool text = single && m_items.first().object->type() == ObjectType::TextBox;
    bool always = single && m_items.first().square, picture = false;
    for (const Item& i : m_items) {
        picture = picture || isPicture(*i.object);
        always = always || (!single && i.object->rotation != 0);
    }
    if (text && h.y) always = true;            // only the sides of a text box change its width alone
    const bool uniform = always || picture != shift;

    QPointF anchor((1 - h.x) / 2.0, (1 - h.y) / 2.0);
    if (uniform) {
        const double f = h.x && h.y ? (tw * w + th * hgt) / std::max(1e-9, w * w + hgt * hgt) : h.x ? tw / std::max(1e-9, w) : th / std::max(1e-9, hgt);
        const int axis = m_flat[0] ? 1 : m_flat[1] ? 0 : hgt > w ? 1 : 0;
        const double s = m_flat[0] && m_flat[1] ? f : solve(axis, limit(f * (axis ? hgt : w), axis ? hgt : w), true, 1);
        return apply(s, s, true, anchor);
    }
    if (text) anchor.setY(0);                  // new lines appear below
    double aim[2] = {tw, th};
    const auto attempt = [&] {
        double sx = 1, sy = 1;
        for (int k = 0; k < 4; ++k) {          // both directions influence the thickness
            if (h.x && !m_flat[0]) sx = solve(0, aim[0], false, sy);
            if (h.y && !m_flat[1]) sy = solve(1, aim[1], false, sx);
        }
        return apply(sx, sy, false, anchor);
    };
    Out out = attempt();
    // Arrow heads turn with their line, which no simple formula covers: aim again by what was missed.
    for (int k = 0; k < 6 && m_heads && m_items.size() <= 50; ++k) {
        const double missed[2] = {h.x && !m_flat[0] ? tw - out.frame.size.width() : 0, h.y && !m_flat[1] ? th - out.frame.size.height() : 0};
        if (std::abs(missed[0]) + std::abs(missed[1]) < 0.1) break;
        for (int a : {0, 1}) aim[a] = std::max(MinObjectSize, aim[a] + missed[a]);
        out = attempt();
    }
    return out;
}

Resizer::Out Resizer::by(double factor) const {
    const double w = m_frame.size.width(), h = m_frame.size.height();
    const int axis = m_flat[0] ? 1 : m_flat[1] ? 0 : h > w ? 1 : 0;
    const double low = std::max(m_flat[axis] ? 0 : least(axis), 1e-6), high = std::max(1.0, MaxObjectSize / std::max({w, h, 1e-9}));
    const double s = std::clamp(factor, low, high);
    return apply(s, s, true, {0.5, 0.5});
}

}  // namespace wb::edit
