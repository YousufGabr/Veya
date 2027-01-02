// Selecting, moving, resizing and rotating with the pointer. While dragging, only the canvas shows the
// change; the document changes once, on release.
#include "EditTools.h"
#include <QElapsedTimer>
#include <QQuickItem>
#include <QTimer>
#include <cmath>

namespace wb::edit {
namespace {

constexpr double DragStartMousePx = 3, DragStartPenPx = 6;
constexpr double EdgeZonePx = 32, EdgeSpeedPx = 900;   // speed per second at the very edge
constexpr double SnapDegrees = 15;                      // with Shift
constexpr double RestDegrees = 45, RestReach = 5;       // turning stops at these angles when it comes this close
constexpr double LassoStepPx = 2;

double length(QPointF p) { return std::hypot(p.x(), p.y()); }

class SelectTool final : public ITool {
public:
    explicit SelectTool(Actions& a) : m_actions(a) {
        m_scroll.setInterval(16);
        QObject::connect(&m_scroll, &QTimer::timeout, &m_scroll, [this] { scroll(); });
    }
    ~SelectTool() override { m_actions.end(this); }

    void event(const PointerEvent& e, ToolContext& c) override {
        switch (e.phase) {
        case Phase::Hover: if (m_mode == Mode::None) hover(e, c); break;
        case Phase::Press: if (m_mode != Mode::None) cancel(c); press(e, c); break;
        case Phase::Move:
            if (m_mode == Mode::None) return;
            m_last = e;
            drag(e, c);
            updateScroll(e, c);
            break;
        case Phase::Release: release(e, c); break;
        case Phase::Cancel: cancel(c); break;
        }
    }
    void cancel(ToolContext& c) override {
        if (m_mode == Mode::None) return;
        stop(c);
        QSet<ObjectId> ids = m_before;
        ids.removeIf([&](const ObjectId& id) { return !c.session.document().object(id); });
        c.selection.set(ids);
        m_actions.showFrame();
    }
    QCursor cursor() const override { return m_cursor; }

private:
    enum class Mode { None, Ignore, Move, Resize, Rotate, Marquee, Lasso };
    enum class Click { Nothing, Only, Remove, Clear };   // what a press without dragging does on release

    static Qt::CursorShape resizeCursor(const Handle& h, double rotation) {
        static constexpr Qt::CursorShape shapes[] = {Qt::SizeHorCursor, Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor};
        const double a = qRadiansToDegrees(std::atan2(h.y, h.x)) + rotation + 720;
        return shapes[int(std::lround(a / 45)) % 4];
    }
    static bool lasso(const ToolContext& c) { return c.options.value(QStringLiteral("lasso")).toBool(); }
    static bool isPicture(ObjectType t) { return t == ObjectType::Image || t == ObjectType::PdfPage; }
    void hover(const PointerEvent& e, ToolContext& c) {
        const auto& f = m_actions.frame();
        const auto h = f ? handleAt(*f, c.canvas, e.screen) : std::nullopt;
        m_cursor = !h ? (lasso(c) && !m_actions.holds(e.screen) ? Qt::CrossCursor : Qt::ArrowCursor) : f->line && !h->rotates() ? Qt::SizeAllCursor : h->rotates() ? Qt::PointingHandCursor : resizeCursor(*h, f->rotation);
    }

    void press(const PointerEvent& e, ToolContext& c) {
        if (c.services.textEditing && c.services.textEditing->active()) c.services.textEditing->commit();
        if (!m_actions.begin(this)) return;
        m_press = m_last = e;
        m_before = c.selection.ids();
        m_click = Click::Nothing;
        m_dragging = m_left[0] = m_left[1] = false;
        m_mode = Mode::Ignore;
        const bool ctrl = e.modifiers & Qt::ControlModifier, shift = e.modifiers & Qt::ShiftModifier;
        const bool editable = m_actions.editable();
        const ObjectPtr hit = topmost(c.session.document(), *c.services.ink, e.board, HitTolerancePx / c.canvas.view().zoom);

        if (e.device == Device::Mouse && e.buttons && !(e.buttons & Qt::LeftButton)) {   // right button: only select
            if (hit && !m_before.contains(hit->id)) c.selection.set({hit->id});
            return;
        }
        if (e.clicks >= 2 && hit && editable && (hit->type() == ObjectType::TextBox || hit->type() == ObjectType::Note)) {
            c.selection.set({hit->id});
            m_mode = Mode::None;
            m_actions.end(this);
            if (c.services.textEditing) c.services.textEditing->begin(hit->id);
            return;
        }
        if (!ctrl && m_actions.frame()) {
            if (const auto h = handleAt(*m_actions.frame(), c.canvas, e.screen)) {
                m_handle = *h;
                m_mode = h->rotates() ? Mode::Rotate : Mode::Resize;
                return;
            }
        }
        m_hit = hit ? hit->id : ObjectId();
        if (lasso(c)) {                // goes around things, also when it begins on one of them
            const bool holds = !ctrl && m_actions.holds(e.screen);
            m_mode = holds ? Mode::Move : Mode::Lasso;
            m_click = hit ? Click::Only : Click::Clear;
            m_path = {e.board};
        } else if (shift) {
            m_mode = Mode::Marquee;
            m_click = hit ? Click::Only : Click::Clear;
        } else if (hit) {
            if (m_before.contains(hit->id)) {
                m_mode = Mode::Move;
                m_click = ctrl ? Click::Remove : Click::Only;
            } else {
                c.selection.set(ctrl ? QSet<ObjectId>(m_before) << hit->id : QSet<ObjectId>{hit->id});
                // Pictures and PDF pages only select on the first click; a second click/drag moves them.
                m_mode = isPicture(hit->type()) ? Mode::Ignore : Mode::Move;
            }
        } else if (!ctrl && m_actions.frame() && contains(*m_actions.frame(), e.board)) {
            m_mode = Mode::Move;       // thin lines would be hard to grab otherwise
            m_click = Click::Clear;
        } else {
            m_mode = Mode::Marquee;
            if (!ctrl) c.selection.clear();
        }
    }

    bool start(ToolContext& c) {       // the pointer moved far enough: it is a drag
        m_dragging = true;
        m_version = m_actions.version();
        if (m_mode == Mode::Marquee || m_mode == Mode::Lasso || m_mode == Mode::Ignore) return true;
        m_objects = m_actions.selected();
        if (!m_actions.editable() || m_objects.isEmpty() || !m_actions.frame()) { m_mode = Mode::Ignore; return true; }
        if (auto* live = dynamic_cast<ILiveSession*>(&c.session)) {
            for (const auto& o : std::as_const(m_objects)) {
                if (live->isLockedByOther(o->id)) {
                    emit live->notice(QObject::tr("Cannot modify an item being edited by another participant."));
                    m_mode = Mode::Ignore;
                    return true;
                }
            }
        }
        m_ids = c.selection.ids();
        m_frame = *m_actions.frame();
        m_pivot = m_actions.pivot();
        if (m_mode == Mode::Resize && m_frame.line) {      // one end moves, the other stays
            const auto [a, b] = lineEnds(*m_objects.first());
            const QPointF end = m_frame.center + turned({m_handle.x * m_frame.size.width() / 2, 0}, m_frame.rotation);
            m_firstEnd = length(end - a) < length(end - b);
            m_fixed = m_firstEnd ? b : a;
            m_grab = m_press.board - (m_firstEnd ? a : b);
        } else if (m_mode == Mode::Resize) {
            m_resizer.emplace(m_actions.resizer(m_objects, m_frame));
            const QPointF at(m_handle.x * m_frame.size.width() / 2, m_handle.y * m_frame.size.height() / 2);
            m_grab = inFrameAxes(m_frame, m_press.board) - at;
        }
        return true;
    }
    // Another device or a shortcut may change the board during the gesture.
    bool stillValid(ToolContext& c) {
        if (m_mode == Mode::Marquee || m_mode == Mode::Lasso || m_mode == Mode::Ignore || m_version == m_actions.version()) return true;
        m_version = m_actions.version();
        for (const auto& o : std::as_const(m_objects)) if (c.session.document().object(o->id) != o) return false;
        return true;
    }

    void drag(const PointerEvent& e, ToolContext& c) {
        if (m_mode == Mode::Lasso && length(e.board - m_path.last()) * c.canvas.view().zoom >= LassoStepPx) m_path << e.board;
        if (!m_dragging) {
            const double far = e.device == Device::Mouse ? DragStartMousePx : DragStartPenPx;
            if (length(e.screen - m_press.screen) < far || !start(c)) return;
        }
        if (!stillValid(c)) { stop(c); m_actions.showFrame(); return; }
        SelectionFrame f = m_frame;
        const bool shift = e.modifiers & Qt::ShiftModifier;
        switch (m_mode) {
        case Mode::Move: {
            m_delta = e.board - m_press.board;
            c.canvas.lift(m_ids, QTransform::fromTranslate(m_delta.x(), m_delta.y()));
            f.center += m_delta;
            break;
        }
        case Mode::Rotate: {
            const QPointF a = m_press.board - m_pivot, b = e.board - m_pivot;
            if (b.isNull()) return;
            m_angle = qRadiansToDegrees(std::atan2(b.y(), b.x()) - std::atan2(a.y(), a.x()));
            const double wanted = m_frame.rotation + m_angle, rest = std::round(wanted / RestDegrees) * RestDegrees;
            if (shift) m_angle = std::round(wanted / SnapDegrees) * SnapDegrees - m_frame.rotation;
            else if (!(e.modifiers & Qt::ControlModifier) && std::abs(wanted - rest) <= RestReach) m_angle = rest - m_frame.rotation;
            QTransform t;
            t.translate(m_pivot.x(), m_pivot.y());
            t.rotate(m_angle);
            t.translate(-m_pivot.x(), -m_pivot.y());
            c.canvas.lift(m_ids, t);
            f.center = m_pivot + turned(m_frame.center - m_pivot, m_angle);
            f.rotation = std::fmod(m_frame.rotation + m_angle + 720, 360.0);
            f.badge = QStringLiteral("%1\u00b0").arg(int(std::lround(f.rotation)) % 360);
            break;
        }
        case Mode::Resize: {
            if (m_frame.line) {
                QPointF d = e.board - m_grab - m_fixed;
                const double l = std::max(length(d), MinObjectSize), step = qDegreesToRadians(SnapDegrees);
                double angle = std::atan2(d.y(), d.x());
                if (shift) angle = std::round(angle / step) * step;
                if (shift || length(d) < l) d = QPointF(std::cos(angle), std::sin(angle)) * l;
                const QPointF end = m_fixed + d;
                m_resized = {withEnds(m_objects.first(), m_firstEnd ? end : m_fixed, m_firstEnd ? m_fixed : end)};
                c.canvas.setPreview(m_resized);
                f = frameOf(m_resized);
                break;
            }
            auto out = m_resizer->drag(m_handle, inFrameAxes(m_frame, e.board) - m_grab, shift);
            m_resized = std::move(out.objects);
            c.canvas.setPreview(m_resized);
            f = out.frame;
            break;
        }
        case Mode::Marquee:
            c.canvas.setMarquee(QRectF(m_press.board, e.board).normalized());
            return;
        case Mode::Lasso:
            c.canvas.setLasso(m_path);
            return;
        default: return;
        }
        c.canvas.setSelectionFrame(f);
    }

    void release(const PointerEvent& e, ToolContext& c) {
        if (m_mode == Mode::None) return;
        drag(e, c);
        const Mode mode = m_mode;
        if (mode == Mode::None) return;          // the gesture became invalid
        if (!m_dragging) {
            stop(c);
            if (m_click == Click::Only) c.selection.set({m_hit});
            else if (m_click == Click::Clear) c.selection.clear();
            else if (m_click == Click::Remove) { auto ids = c.selection.ids(); ids.remove(m_hit); c.selection.set(ids); }
            return;
        }
        if (mode == Mode::Marquee || mode == Mode::Lasso) {
            const bool free = mode == Mode::Lasso;
            const QRectF r = free ? m_path.boundingRect() : QRectF(m_press.board, e.board).normalized();
            QSet<ObjectId> ids;
            if (e.modifiers & Qt::ControlModifier) ids = c.selection.ids();
            for (const auto& o : c.session.document().query(r)) if ((free ? shareInside(*o, m_path) : shareInside(*o, r)) >= 0.5) ids.insert(o->id);
            stop(c);
            c.selection.set(ids);
            return;
        }
        if (mode == Mode::Ignore) { stop(c); return; }
        QVector<Change> changes;
        changes.reserve(m_objects.size());
        const auto change = [&](const ObjectPtr& from, const ObjectPtr& to) { if (from != to) changes << Change{from, to}; };
        if (mode == Mode::Move) for (const auto& o : std::as_const(m_objects)) change(o, moved(o, m_delta));
        if (mode == Mode::Rotate) for (const auto& o : std::as_const(m_objects)) change(o, rotated(o, m_angle, m_pivot));
        if (mode == Mode::Resize) for (qsizetype i = 0; i < m_resized.size(); ++i) change(m_objects[i], m_resized[i]);
        m_mode = Mode::None;                      // the document's signals must not find a gesture any more
        m_actions.apply(mode == Mode::Move ? QCoreApplication::translate("wb::edit::Actions", "Move")
                        : mode == Mode::Rotate ? QCoreApplication::translate("wb::edit::Actions", "Rotate")
                                               : QCoreApplication::translate("wb::edit::Actions", "Resize"), std::move(changes));
        stop(c);                                  // after apply, so the old place never shows again
        m_actions.showFrame();
    }

    void stop(ToolContext& c) {                   // ends the gesture and what it shows
        m_scroll.stop();
        m_mode = Mode::None;
        if (m_dragging) { c.canvas.drop(); c.canvas.setPreview({}); c.canvas.setMarquee({}); c.canvas.setLasso({}); }
        m_path.clear();
        m_dragging = false;
        m_objects.clear(); m_resized.clear(); m_ids.clear();
        m_resizer.reset();
        m_actions.end(this);
    }

    // ---- scrolling at the edge of the window
    static double depth(double at, double size) {  // -1 to 1; 0 = not near an edge
        if (at < EdgeZonePx) return -std::min(1.0, (EdgeZonePx - at) / EdgeZonePx);
        if (at > size - EdgeZonePx) return std::min(1.0, (at - size + EdgeZonePx) / EdgeZonePx);
        return 0;
    }
    QPointF speed(const PointerEvent& e, ToolContext& c) {
        const QQuickItem* item = c.canvas.item();
        const double now[2] = {depth(e.screen.x(), item->width()), depth(e.screen.y(), item->height())};
        const double first[2] = {depth(m_press.screen.x(), item->width()), depth(m_press.screen.y(), item->height())};
        double v[2];
        for (int a : {0, 1}) {
            // A drag that starts near the edge scrolls only when it goes further out.
            if (now[a] == 0) m_left[a] = true;
            v[a] = m_left[a] || first[a] * now[a] <= 0 ? now[a] : std::abs(now[a]) > std::abs(first[a]) ? now[a] - first[a] : 0;
        }
        return QPointF(v[0], v[1]) * EdgeSpeedPx;
    }
    void updateScroll(const PointerEvent& e, ToolContext& c) {
        const bool active = m_dragging && (m_mode == Mode::Move || m_mode == Mode::Resize || m_mode == Mode::Marquee) && !speed(e, c).isNull();
        if (!active) { m_scroll.stop(); return; }
        m_context = &c;
        if (!m_scroll.isActive()) { m_clock.start(); m_scroll.start(); }
    }
    void scroll() {
        if (m_mode == Mode::None || m_actions.context() != m_context) { m_scroll.stop(); return; }
        ToolContext& c = *m_context;
        const double seconds = std::min<qint64>(m_clock.restart(), 50) / 1000.0;
        Viewport v = c.canvas.view();
        v.center += speed(m_last, c) * seconds / v.zoom;
        c.canvas.setView(v, false);
        m_last.board = c.canvas.toBoard(m_last.screen);
        drag(m_last, c);
    }

    Actions& m_actions;
    Mode m_mode = Mode::None;
    Click m_click = Click::Nothing;
    PointerEvent m_press, m_last;
    ObjectId m_hit;
    QSet<ObjectId> m_before, m_ids;               // the selection before the press; the objects being changed
    QVector<ObjectPtr> m_objects, m_resized;
    SelectionFrame m_frame;
    Handle m_handle;
    std::optional<Resizer> m_resizer;
    QPointF m_grab, m_delta, m_pivot;
    QPolygonF m_path;                             // the lasso, on the board
    QPointF m_fixed;                              // the end of a line that stays, and whether the first one moves
    bool m_firstEnd = false;
    double m_angle = 0;
    bool m_dragging = false;
    bool m_left[2] = {false, false};              // the pointer has been away from the edge, per axis
    quint64 m_version = 0;
    Qt::CursorShape m_cursor = Qt::ArrowCursor;
    QTimer m_scroll;
    QElapsedTimer m_clock;
    ToolContext* m_context = nullptr;
};

}  // namespace

std::unique_ptr<ITool> makeSelectTool(Actions& a) { return std::make_unique<SelectTool>(a); }
}  // namespace wb::edit
