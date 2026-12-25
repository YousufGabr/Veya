// Stand-in: click to select, drag to move, erase whole objects, simple shapes.
#include "Services.h"
#include <cmath>

namespace wb {
namespace {

ObjectPtr topmost(ToolContext& c, QPointF board, double tolerance) {
    const auto v = c.session.document().query(QRectF(board, QSizeF()).adjusted(-tolerance, -tolerance, tolerance, tolerance));
    for (auto it = v.crbegin(); it != v.crend(); ++it) {
        const bool hit = isInk((*it)->type()) ? c.services.ink->hit(**it, board, tolerance)
                                              : localBounds(**it).contains(worldTransform(**it).inverted().map(board));
        if (hit) return *it;
    }
    return nullptr;
}

struct Actions final : QObject, IEditActions {
    void setContext(ToolContext* c) override {
        if (m) { m->selection.disconnect(this); m->session.document().disconnect(this); }
        m = c;
        if (!m) return;
        connect(&m->selection, &Selection::changed, this, [this] { frame(); });
        connect(&m->session.document(), &Document::changed, this, [this] {
            QSet<ObjectId> ids = m->selection.ids();
            ids.removeIf([this](const ObjectId& id) { return !m->session.document().object(id); });
            m->selection.set(ids);
            frame();
        });
    }
    void frame() {
        QRectF r;
        const auto sel = selected();
        for (const auto& o : sel) r = r.isNull() ? worldBounds(*o) : r.united(worldBounds(*o));
        if (sel.isEmpty()) m->canvas.setSelectionFrame({});
        else if (sel.size() == 1) m->canvas.setSelectionFrame(SelectionFrame{worldTransform(*sel[0]).map(localBounds(*sel[0]).center()), localBounds(*sel[0]).size(), sel[0]->rotation, true, {}});
        else m->canvas.setSelectionFrame(SelectionFrame{r.center(), r.size(), 0, true, {}});
    }
    QVector<ObjectPtr> selected() const {
        QVector<ObjectPtr> out;
        if (m && !m->selection.isEmpty()) for (const auto& o : m->session.document().inOrder()) if (m->selection.ids().contains(o->id)) out << o;
        return out;
    }
    QPointF middle() const {
        QRectF r;
        for (const auto& o : selected()) r = r.isNull() ? worldBounds(*o) : r.united(worldBounds(*o));
        return r.center();
    }
    template <class F> void each(const QString& label, F f) {
        Command c{label, {}, {}, {}};
        for (const auto& o : selected()) if (const ObjectPtr n = f(o); n != o) c.changes << Change{o, n};
        if (!c.changes.isEmpty()) m->session.document().apply(c);
    }
    void add(const QVector<ObjectPtr>& objects, QPointF delta) {
        if (!m || objects.isEmpty()) return;
        Command c{tr("Paste"), {}, {}, {}};
        QSet<ObjectId> ids;
        for (const auto& o : objects) {
            Object n = *o;
            n.id = newId(); n.z.clear(); n.origin += delta; n.created = 0; n.revision = 0;
            ids.insert(n.id);
            c.changes << Change{nullptr, makeObject(std::move(n))};
        }
        m->session.document().apply(c);
        m->selection.set(ids);
    }
    void setLineStyle(LineStyle) override {}
    bool holds(QPointF) const override { return false; }
    void copy() override { if (const auto s = selected(); !s.isEmpty()) m_clipboard = s; }
    void cut() override { copy(); deleteSelected(); }
    void paste(std::optional<QPointF> at) override {
        if (!m || m_clipboard.isEmpty()) return;
        QRectF r;
        for (const auto& o : m_clipboard) r = r.isNull() ? worldBounds(*o) : r.united(worldBounds(*o));
        add(m_clipboard, at.value_or(m->canvas.view().center) - r.center());
    }
    void duplicate() override { add(selected(), {16, 16}); }
    void deleteSelected() override { each(tr("Delete"), [](const ObjectPtr&) { return ObjectPtr(); }); }
    void selectAll() override {
        if (!m) return;
        QSet<ObjectId> ids;
        for (const auto& o : m->session.document().inOrder()) ids.insert(o->id);
        m->selection.set(ids);
    }
    void recolor(QRgb c) override { each(tr("Color"), [c](const ObjectPtr& o) { return recolored(o, c); }); }
    void setNoteFill(QRgb c) override {
        each(tr("Note color"), [c](const ObjectPtr& o) {
            if (!o->as<NoteData>()) return o;
            Object n = *o;
            std::get<NoteData>(n.data).fill = c | 0xff000000;
            return ObjectPtr(std::make_shared<const Object>(std::move(n)));
        });
    }
    void toFront() override {
        if (!m) return;
        QByteArray z = m->session.document().zTop();
        each(tr("To front"), [&](const ObjectPtr& o) { Object n = *o; n.z = z; z = Document::zBetween(z, {}); return ObjectPtr(std::make_shared<const Object>(std::move(n))); });
    }
    void toBack() override {
        const auto s = selected();
        if (s.isEmpty()) return;
        QVector<QByteArray> keys(s.size());
        QByteArray z = m->session.document().zBottom();
        for (qsizetype i = s.size() - 1; i >= 0; --i) { keys[i] = z; z = Document::zBetween({}, z); }
        qsizetype i = 0;
        each(tr("To back"), [&](const ObjectPtr& o) { Object n = *o; n.z = keys[i++]; return ObjectPtr(std::make_shared<const Object>(std::move(n))); });
    }
    void rotateBy(double d) override { const QPointF c = middle(); each(tr("Rotate"), [=](const ObjectPtr& o) { return rotated(o, d, c); }); }
    void nudge(QPointF d) override { each(tr("Move"), [d](const ObjectPtr& o) { return moved(o, d); }); }
    void resizeBy(double f) override {
        const QPointF c = middle();
        each(tr("Resize"), [=, this](const ObjectPtr& o) { return resized(o, f, f, c, m->settings.thicknessPolicy()); });
    }
    ToolContext* m = nullptr;
    QVector<ObjectPtr> m_clipboard;
};

struct Select final : ITool {
    void event(const PointerEvent& e, ToolContext& c) override {
        const double tol = 6 / c.canvas.view().zoom;
        if (e.phase == Phase::Press) {
            const ObjectPtr o = topmost(c, e.board, tol);
            m_start = e.board;
            if (o) {
                QSet<ObjectId> ids = c.selection.ids();
                if (e.modifiers & Qt::ControlModifier) { if (!ids.remove(o->id)) ids.insert(o->id); }
                else if (!ids.contains(o->id)) ids = {o->id};
                c.selection.set(ids);
                m_mode = Move;
            } else { if (!(e.modifiers & Qt::ControlModifier)) c.selection.clear(); m_mode = Marquee; }
        } else if (e.phase == Phase::Move && m_mode == Move) {
            c.canvas.lift(c.selection.ids(), QTransform::fromTranslate(e.board.x() - m_start.x(), e.board.y() - m_start.y()));
        } else if (e.phase == Phase::Move && m_mode == Marquee) {
            c.canvas.setMarquee(QRectF(m_start, e.board).normalized());
        } else if (e.phase == Phase::Release) {
            if (m_mode == Move) { c.canvas.drop(); if (e.board != m_start) c.services.edit->nudge(e.board - m_start); }
            if (m_mode == Marquee && e.board != m_start) {
                const QRectF r = QRectF(m_start, e.board).normalized();
                QSet<ObjectId> ids;
                for (const auto& o : c.session.document().query(r)) if (r.contains(worldBounds(*o).center())) ids.insert(o->id);
                c.selection.set(ids);
            }
            cancel(c);
        } else if (e.phase == Phase::Cancel) cancel(c);
    }
    void cancel(ToolContext& c) override { m_mode = None; c.canvas.drop(); c.canvas.setMarquee({}); }
    QCursor cursor() const override { return Qt::ArrowCursor; }
    enum { None, Move, Marquee } m_mode = None;
    QPointF m_start;
};

struct Erase final : ITool {
    void event(const PointerEvent& e, ToolContext& c) override {
        const double px = c.settings.eraserSizePx() / 2;
        if (e.phase == Phase::Press) { m_down = true; m_ids.clear(); }
        if (e.phase == Phase::Cancel) { cancel(c); return; }
        c.canvas.setEraserCircle(EraserCircle{e.screen, px});
        const auto mode = EraseMode(c.options.value(QStringLiteral("mode"), int(c.settings.eraseMode())).toInt());
        if (m_down) {
            const double r = px / c.canvas.view().zoom;
            for (const auto& o : c.session.document().query(QRectF(e.board, QSizeF()).adjusted(-r, -r, r, r))) {
                if (!isErasable(o->type(), mode)) continue;
                if (!isInk(o->type()) || c.services.ink->hit(*o, e.board, r)) m_ids.insert(o->id);
            }
            c.canvas.setFaded(m_ids);
        }
        if (e.phase == Phase::Release) {
            Command cmd{QStringLiteral("Erase"), {}, {}, {}};
            for (const auto& id : std::as_const(m_ids)) cmd.changes << Change{c.session.document().object(id), nullptr};
            c.canvas.setFaded({});
            if (!cmd.changes.isEmpty()) c.session.document().apply(cmd);
            m_down = false;
        }
    }
    void cancel(ToolContext& c) override { m_down = false; m_ids.clear(); c.canvas.setFaded({}); c.canvas.setEraserCircle({}); }
    QCursor cursor() const override { return Qt::BlankCursor; }
    bool m_down = false;
    QSet<ObjectId> m_ids;
};

template <bool Arrow> struct Shape final : ITool {
    ObjectPtr build(QPointF to, ToolContext& c) const {
        ShapeData s;
        s.color = c.pen.color; s.texture = c.pen.texture; s.thickness = c.pen.thickness;
        const QPointF half = (to - m_start) / 2;
        const QString kind = Arrow ? QStringLiteral("line") : c.options.value(QStringLiteral("shape"), QStringLiteral("rectangle")).toString();
        const double w = std::abs(half.x()), h = std::abs(half.y());
        if (kind == u"line") {
            s.vertices = {-half, half};
            s.headEnd = Arrow;
            s.headStart = Arrow && c.options.value(QStringLiteral("double")).toBool();
        } else if (kind == u"ellipse") { s.kind = ShapeKind::Ellipse; s.vertices = {QPointF(w, h)}; }
        else {
            s.kind = ShapeKind::Polygon;
            if (kind == u"triangle") s.vertices = {{0, -h}, {w, h}, {-w, h}};
            else if (kind == u"diamond") s.vertices = {{0, -h}, {w, 0}, {0, h}, {-w, 0}};
            else s.vertices = {{-w, -h}, {w, -h}, {w, h}, {-w, h}};
        }
        Object o;
        o.id = m_id;
        o.origin = m_start + half;
        o.data = s;
        return makeObject(std::move(o));
    }
    void event(const PointerEvent& e, ToolContext& c) override {
        if (e.phase == Phase::Press) { m_down = true; m_start = e.board; m_id = newId(); }
        if (!m_down) return;
        if (e.phase == Phase::Move) c.canvas.setPreview({build(e.board, c)});
        if (e.phase == Phase::Release) {
            const ObjectPtr o = build(e.board, c);
            const QPointF d = e.board - m_start;
            cancel(c);
            if (std::hypot(d.x(), d.y()) < 4) return;
            c.session.document().apply({QStringLiteral("Add shape"), {{nullptr, o}}, {}, {}});
            c.selection.set({o->id});
        }
        if (e.phase == Phase::Cancel) cancel(c);
    }
    void cancel(ToolContext& c) override { m_down = false; c.canvas.setPreview({}); }
    QCursor cursor() const override { return Qt::CrossCursor; }
    bool m_down = false;
    QPointF m_start;
    ObjectId m_id;
};
}  // namespace

void installEdit(Services& s) {
    s.edit = s.make<Actions>();
    s.tools.insert(ToolId::Select, [] { return std::make_unique<Select>(); });
    s.tools.insert(ToolId::Erase, [] { return std::make_unique<Erase>(); });
    s.tools.insert(ToolId::Shape, [] { return std::make_unique<Shape<false>>(); });
    s.tools.insert(ToolId::Arrow, [] { return std::make_unique<Shape<true>>(); });
}
}  // namespace wb
