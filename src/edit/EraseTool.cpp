// The two erasers. Pictures and PDF pages are never touched: isErasable decides.
#include "EditTools.h"
#include <algorithm>
#include <cmath>

namespace wb::edit {
namespace {

QRectF around(QPointF a, QPointF b, double r) { return QRectF(a, b).normalized().adjusted(-r, -r, r, r); }
bool meet(const QRectF& a, const QRectF& b) {      // also for areas without width or height
    return a.left() <= b.right() && b.left() <= a.right() && a.top() <= b.bottom() && b.top() <= a.bottom();
}

class EraseTool final : public ITool {
public:
    explicit EraseTool(Actions& a) : m_actions(a) {}
    ~EraseTool() override { m_actions.end(this); }

    void event(const PointerEvent& e, ToolContext& c) override {
        if (e.phase == Phase::Cancel) { cancel(c); return; }
        const double px = std::max(0.5, double(c.settings.eraserSizePx()) / 2);
        c.canvas.setEraserCircle(EraserCircle{e.screen, px});
        if (e.phase == Phase::Press) {
            if (m_down) finish(c, false);
            if (c.services.textEditing && c.services.textEditing->active()) c.services.textEditing->commit();
            if (!m_actions.editable() || !m_actions.begin(this)) return;
            m_down = true;
            const int mode = c.options.value(QStringLiteral("mode"), int(c.settings.eraseMode())).toInt();
            m_mode = mode == int(EraseMode::Object) ? EraseMode::Object : EraseMode::Normal;
            m_last = e.board;
        }
        if (!m_down || e.phase == Phase::Hover) return;
        const double radius = px / c.canvas.view().zoom;
        if (e.phase != Phase::Move || std::hypot(e.board.x() - m_last.x(), e.board.y() - m_last.y()) > radius * 0.1) {
            if (m_mode == EraseMode::Normal) rub(m_last, e.board, radius, c); else mark(m_last, e.board, radius, c);
            m_last = e.board;
        }
        if (e.phase == Phase::Release) finish(c, true);
    }
    void cancel(ToolContext& c) override {
        finish(c, false);
        c.canvas.setEraserCircle({});
    }
    QCursor cursor() const override { return Qt::BlankCursor; }

private:
    struct Rubbed { ObjectPtr original; QVector<ObjectPtr> pieces; };

    void rub(QPointF a, QPointF b, double r, ToolContext& c) {
        const QRectF area = around(a, b, r);
        const QVector<QPointF> path = a == b ? QVector<QPointF>{a} : QVector<QPointF>{a, b};
        bool changed = false;
        auto* live = dynamic_cast<ILiveSession*>(&c.session);
        for (const auto& o : c.session.document().query(area)) {
            if (!isErasable(o->type(), EraseMode::Normal)) continue;
            if (live && live->isLockedByOther(o->id)) continue;
            const auto known = m_rubbed.constFind(o->id);
            const QVector<ObjectPtr> now = known != m_rubbed.constEnd() ? known->pieces : QVector<ObjectPtr>{o};
            QVector<ObjectPtr> next;
            bool cut = false;
            for (const auto& p : now) {
                const auto left = meet(worldBounds(*p), area) ? c.services.ink->erase(p, path, r) : std::nullopt;
                if (left) { next += *left; cut = true; } else next << p;
            }
            if (!cut) continue;
            m_rubbed.insert(o->id, {o, next});
            changed = true;
        }
        if (!changed) return;
        QSet<ObjectId> originals;
        QVector<ObjectPtr> pieces;
        for (const auto& x : std::as_const(m_rubbed)) { originals.insert(x.original->id); pieces += x.pieces; }
        c.canvas.setHidden(originals);
        c.canvas.setPreview(pieces);
    }
    void mark(QPointF a, QPointF b, double r, ToolContext& c) {
        const QRectF area = around(a, b, r);
        const int steps = std::max(1, int(std::ceil(std::hypot(b.x() - a.x(), b.y() - a.y()) / (r / 2))));
        const auto before = m_marked.size();
        auto* live = dynamic_cast<ILiveSession*>(&c.session);
        for (const auto& o : c.session.document().query(area)) {
            if (!isErasable(o->type(), EraseMode::Object) || m_marked.contains(o->id)) continue;
            if (live && live->isLockedByOther(o->id)) continue;
            const QRectF near = worldBounds(*o).adjusted(-r, -r, r, r);
            for (int k = 0; k <= steps; ++k) {
                const QPointF p = a + (b - a) * (double(k) / steps);
                if (near.contains(p) && touches(*o, *c.services.ink, p, r)) { m_marked.insert(o->id, o); break; }
            }
        }
        if (m_marked.size() != before) c.canvas.setFaded(QSet<ObjectId>(m_marked.keyBegin(), m_marked.keyEnd()));
    }
    void finish(ToolContext& c, bool keep) {
        if (!m_down) return;
        m_down = false;
        QVector<Change> changes;
        const Document& doc = c.session.document();
        if (keep) {
            // An object that something else changed in the meantime stays as it is now.
            for (const auto& o : std::as_const(m_marked)) if (doc.object(o->id) == o) changes << Change{o, nullptr};
            for (const auto& x : std::as_const(m_rubbed)) {
                if (doc.object(x.original->id) != x.original) continue;
                changes << Change{x.original, nullptr};
                for (const auto& p : x.pieces) changes << Change{nullptr, p};
            }
        }
        const bool marked = !m_marked.isEmpty(), rubbed = !m_rubbed.isEmpty();
        m_marked.clear(); m_rubbed.clear();
        m_actions.apply(QCoreApplication::translate("wb::edit::Actions", "Erase"), std::move(changes));
        if (marked) c.canvas.setFaded({});
        if (rubbed) { c.canvas.setPreview({}); c.canvas.setHidden({}); }
        m_actions.end(this);
    }

    Actions& m_actions;
    bool m_down = false;
    EraseMode m_mode = EraseMode::Normal;
    QPointF m_last;
    QHash<ObjectId, Rubbed> m_rubbed;             // normal eraser: what is left of each object
    QHash<ObjectId, ObjectPtr> m_marked;          // object eraser: deleted on release
};

}  // namespace

std::unique_ptr<ITool> makeEraseTool(Actions& a) { return std::make_unique<EraseTool>(a); }
}  // namespace wb::edit
