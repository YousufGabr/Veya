// The two erasers. Pictures and PDF pages are never touched: isErasable decides.
#include "EditTools.h"
#include <algorithm>
#include <cmath>

namespace wb::edit {
namespace {

constexpr double MinSpeedPxPerSec = 260.0;     // slow precision erasing stays at base size
constexpr double MaxSpeedPxPerSec = 1600.0;    // fast scrubbing reaches max adaptive scale
constexpr double MaxAdaptiveScale = 3.5;       // e.g. 24 px base -> up to 84 px diameter
constexpr double MaxAdaptiveRadiusPx = 140.0;  // cap screen radius (280 px diameter)
constexpr double SpeedTauSec = 0.045;          // velocity low-pass filter
constexpr double GrowTauSec = 0.08;            // fast smooth swell on acceleration
constexpr double ShrinkTauSec = 0.18;          // gentle decay when slowing down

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
        const double basePx = std::max(0.5, double(c.settings.eraserSizePx()) / 2.0);
        if (e.phase == Phase::Press) {
            if (m_down) finish(c, false);
            m_radiusPx = basePx;
            m_speedPx = 0.0;
            m_lastScreen = e.screen;
            m_lastTimeUs = e.timeUs;
            c.canvas.setEraserCircle(EraserCircle{e.screen, basePx});
            if (c.services.textEditing && c.services.textEditing->active()) c.services.textEditing->commit();
            if (!m_actions.editable() || !m_actions.begin(this)) return;
            m_down = true;
            const int mode = c.options.value(QStringLiteral("mode"), int(c.settings.eraseMode())).toInt();
            m_mode = mode == int(EraseMode::Object) ? EraseMode::Object : EraseMode::Normal;
            m_last = e.board;
        } else if (!m_down || e.phase == Phase::Hover) {
            m_radiusPx = basePx;
            m_speedPx = 0.0;
            c.canvas.setEraserCircle(EraserCircle{e.screen, basePx});
            return;
        } else {
            updateAdaptiveRadius(e, basePx, c.settings.adaptiveEraser());
            c.canvas.setEraserCircle(EraserCircle{e.screen, m_radiusPx});
        }
        const double radius = m_radiusPx / c.canvas.view().zoom;
        if (e.phase != Phase::Move || std::hypot(e.board.x() - m_last.x(), e.board.y() - m_last.y()) > radius * 0.1) {
            if (m_mode == EraseMode::Normal) rub(m_last, e.board, radius, c); else mark(m_last, e.board, radius, c);
            m_last = e.board;
        }
        if (e.phase == Phase::Release) {
            finish(c, true);
            m_radiusPx = basePx;
            m_speedPx = 0.0;
            c.canvas.setEraserCircle(EraserCircle{e.screen, basePx});
        }
    }
    void cancel(ToolContext& c) override {
        finish(c, false);
        m_speedPx = 0.0;
        m_radiusPx = 0.0;
        c.canvas.setEraserCircle({});
    }
    QCursor cursor() const override { return Qt::BlankCursor; }

private:
    struct Rubbed { ObjectPtr original; QVector<ObjectPtr> pieces; };

    void updateAdaptiveRadius(const PointerEvent& e, double basePx, bool enabled) {
        if (!enabled) {
            m_radiusPx = basePx;
            m_speedPx = 0.0;
            m_lastScreen = e.screen;
            m_lastTimeUs = e.timeUs;
            return;
        }
        const qint64 du = e.timeUs - m_lastTimeUs;
        if (du <= 100) return;
        const double rawDt = double(du) * 1e-6;
        const double dt = std::min(rawDt, 0.25);
        const double distPx = std::hypot(e.screen.x() - m_lastScreen.x(), e.screen.y() - m_lastScreen.y());
        const double instSpeed = distPx / rawDt;
        const double alphaSpeed = 1.0 - std::exp(-dt / SpeedTauSec);
        m_speedPx += (instSpeed - m_speedPx) * alphaSpeed;
        const double t = std::clamp((m_speedPx - MinSpeedPxPerSec) / (MaxSpeedPxPerSec - MinSpeedPxPerSec), 0.0, 1.0);
        const double smooth = t * t * (3.0 - 2.0 * t);
        const double targetPx = std::min(std::max(basePx, MaxAdaptiveRadiusPx), basePx * (1.0 + (MaxAdaptiveScale - 1.0) * smooth));
        const double tau = targetPx > m_radiusPx ? GrowTauSec : ShrinkTauSec;
        const double alphaR = 1.0 - std::exp(-dt / tau);
        m_radiusPx += (targetPx - m_radiusPx) * alphaR;
        m_lastScreen = e.screen;
        m_lastTimeUs = e.timeUs;
    }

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
    double m_radiusPx = 0.0;
    double m_speedPx = 0.0;
    QPointF m_lastScreen;
    qint64 m_lastTimeUs = 0;
    QHash<ObjectId, Rubbed> m_rubbed;             // normal eraser: what is left of each object
    QHash<ObjectId, ObjectPtr> m_marked;          // object eraser: deleted on release
};

}  // namespace

std::unique_ptr<ITool> makeEraseTool(Actions& a) { return std::make_unique<EraseTool>(a); }
}  // namespace wb::edit
