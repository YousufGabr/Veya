#include "DrawTool.h"
#include <QCoreApplication>
#include <QGuiApplication>
#include <QPainter>
#include <QPixmap>
#include <QQuickItem>
#include <QQuickWindow>
#include <cmath>

namespace wb {
namespace {
constexpr qint64 TwoStrokeArrowUs = 1'500'000;
constexpr int ConfirmHoldMs = 12, MaxConfirms = 8;
constexpr double AdjustMinPx = 3;         // smaller movements after the hold change nothing
constexpr double DotMinPx = 6, DotMaxPx = 80;     // diameter without the outline
constexpr double StraightMinPx = 24;      // shorter lines are never the shaft of an arrow
constexpr double StraightDeviation = 0.05;  // largest distance from the direct line / length
constexpr double StraightDetour = 1.12;     // drawn length / direct length

double length(QPointF p) { return std::hypot(p.x(), p.y()); }
QString label(const char* text) { return QCoreApplication::translate("DrawTool", text); }
}  // namespace

DrawTool::DrawTool(Services& s) : m_services(s), m_stroke(s.newStroke()), m_hold(s.newHold()) {
    m_timer.setSingleShot(true);
    m_timer.setTimerType(Qt::PreciseTimer);
    QObject::connect(&m_timer, &QTimer::timeout, &m_timer, [this] { timeout(); });
}

void DrawTool::event(const PointerEvent& e, ToolContext& c) {
    switch (e.phase) {
    case Phase::Hover: updateDot(c); break;
    case Phase::Press: press(e, c); break;
    case Phase::Move: if (m_state != State::Idle) move(e, c); break;
    case Phase::Release: if (m_state != State::Idle) release(e, c); break;
    case Phase::Cancel: cancel(c); break;
    }
}

void DrawTool::cancel(ToolContext& c) {
    if (m_state == State::Idle) return;
    m_stroke->cancel();
    c.canvas.setLive(nullptr);
    if (m_state == State::Shape) c.canvas.setPreview({});
    stop();
}

// ---- the cursor

QCursor DrawTool::cursor() const { return m_state == State::Idle ? m_dot : QCursor(Qt::BlankCursor); }

void DrawTool::updateDot(const ToolContext& c) {
    const QQuickItem* item = c.canvas.item();
    const double dpr = item && item->window() ? item->window()->effectiveDevicePixelRatio() : qGuiApp->devicePixelRatio();
    const double size = std::clamp(c.pen.thickness * c.canvas.view().zoom, DotMinPx, DotMaxPx);
    QRgb color = c.pen.color;
    if (c.pen.texture == Texture::Highlighter) color = highlighterOn(color, isDark(c.session.document().style().background));
    const QVector<double> looks{dpr, size, double(color)};
    if (looks == m_dotLooks) return;
    m_dotLooks = looks;
    // The pen's color in a thin white ring and a grey one, so that it can be seen on every background.
    const int side = 2 * int(std::ceil(size / 2 + 3));
    QPixmap p(qRound(side * dpr), qRound(side * dpr));
    p.setDevicePixelRatio(dpr);
    p.fill(Qt::transparent);
    {
        QPainter q(&p);
        q.setRenderHint(QPainter::Antialiasing);
        q.setPen(Qt::NoPen);
        const auto circle = [&](double radius, QColor fill) { q.setBrush(fill); q.drawEllipse(QPointF(side / 2.0, side / 2.0), radius, radius); };
        circle(size / 2 + 2, QColor(0x50, 0x58, 0x64));
        circle(size / 2 + 1.25, Qt::white);
        circle(size / 2, QColor(color));
    }
    m_dot = QCursor(p, side / 2, side / 2);
}

void DrawTool::stop() {
    m_straight = false;
    m_timer.stop();
    m_state = State::Idle;
    m_context = nullptr;
    m_path.clear();
}

void DrawTool::press(const PointerEvent& e, ToolContext& c) {
    cancel(c);
    if (c.session.readOnly()) return;
    m_state = State::Drawing;
    m_context = &c;
    m_pen = c.pen;
    m_lastPressure = 0.5;
    m_triedAt = -1;
    m_hold->reset();
    m_stroke->begin(m_pen, c.canvas.view().zoom);
    if (m_line) {
        const ObjectPtr o = c.session.document().object(m_line->id);
        const qint64 since = e.timeUs - m_line->endedUs;
        m_lineCounts = o && o->revision == m_lineRevision && since >= 0 && since <= TwoStrokeArrowUs;
        if (!m_lineCounts) m_line.reset();
    } else m_lineCounts = false;
    m_straight = e.modifiers & Qt::ShiftModifier;
    add(e, c);
}

void DrawTool::add(const PointerEvent& e, ToolContext& c) {
    m_last = e;
    if (!e.hasPressure || e.pressure > 0) m_lastPressure = e.pressure;
    m_stroke->add({e.board, m_lastPressure, e.hasPressure, e.timeUs});
    if (m_path.isEmpty() || m_path.last() != e.board) m_path << e.board;
    c.canvas.setLive(&m_stroke->live());
    m_hold->add(e.screen, e.timeUs);
    waitForHold();
}

void DrawTool::move(const PointerEvent& e, ToolContext& c) {
    if (m_state == State::Drawing && m_straight) {      // as in OneNote: Shift first, then the line
        if (length(e.screen - m_last.screen) < AdjustMinPx) return;
        m_state = State::Shape;
        const QPointF from = m_last.board;
        m_start = {};
        m_start.origin = (from + e.board) / 2;
        m_start.shape.vertices = {from - m_start.origin, e.board - m_start.origin};
        m_start.shape.texture = m_pen.texture;
        m_start.shape.color = m_pen.color;
        m_start.shape.thickness = m_pen.thickness;
        m_shape = m_start;
        m_holdPos = e.board;
        m_holdScreen = e.screen;
        m_adjusting = true;
        m_shapeId = newId();
        m_stroke->add({e.board, m_lastPressure, e.hasPressure, e.timeUs});
        m_last = e;
        m_shape = m_services.shapes->adjust(m_start, m_holdPos, e.board, e.modifiers & Qt::ShiftModifier);
        showShape(c);
        c.canvas.setLive(nullptr);
        return;
    }
    if (m_state == State::Drawing) {
        add(e, c);
        return;
    }
    m_last = e;
    if (adjust(e)) showShape(c);
}

// The recognizer does not know the zoom, so trembling is kept away from it here.
bool DrawTool::adjust(const PointerEvent& e) {
    if (!m_adjusting && length(e.screen - m_holdScreen) < AdjustMinPx) return false;
    m_adjusting = true;
    m_shape = m_services.shapes->adjust(m_start, m_holdPos, e.board, e.modifiers & Qt::ShiftModifier);
    return true;
}

// ---- holding still

// holdAtUs is in the time of the events, so only the difference to the last event is used.
void DrawTool::waitForHold() {
    m_timer.stop();
    m_confirming = 0;
    if (m_straight) return;
    const qint64 at = m_hold->holdAtUs();
    if (at < 0 || at == m_triedAt) return;
    if (m_last.timeUs >= at) held(at, *m_context);
    else m_timer.start(int((at - m_last.timeUs + 999) / 1000));
}

void DrawTool::timeout() {
    if (m_state != State::Drawing || !m_context) return;
    // After a pause of the program, movements may still be waiting. They arrive during a second short wait,
    // unless that was interrupted as well.
    const bool interrupted = m_confirming && m_confirmAge.elapsed() > 2 * ConfirmHoldMs && m_confirming < MaxConfirms;
    if (!m_confirming || interrupted) {
        ++m_confirming;
        m_confirmAge.start();
        m_timer.start(ConfirmHoldMs);
        return;
    }
    m_confirming = 0;
    held(m_hold->holdAtUs(), *m_context);
}

void DrawTool::held(qint64 atUs, ToolContext& c) {
    m_triedAt = m_hold->holdAtUs();
    const auto shape = m_services.shapes->recognize(m_path, m_pen, atUs, m_lineCounts ? m_line : std::nullopt);
    if (!shape) return;
    m_state = State::Shape;
    m_start = m_shape = *shape;
    if (!m_lineCounts || !m_line) m_start.usesPreviousLine = m_shape.usesPreviousLine = false;
    m_holdPos = m_last.board;
    m_holdScreen = m_last.screen;
    m_adjusting = false;
    if (m_start.usesPreviousLine) {          // a second head keeps the first one
        if (const ObjectPtr o = c.session.document().object(m_line->id))
            if (const auto* line = o->as<ShapeData>()) {
                m_start.shape.headStart |= line->headStart;
                m_start.shape.headEnd |= line->headEnd;
            }
        m_shape = m_start;
    }
    m_shapeId = newId();
    showShape(c);
    c.canvas.setLive(nullptr);
}

ObjectPtr DrawTool::shapeObject(ObjectId id) const {
    Object o;
    o.id = id;
    o.origin = m_shape.origin;
    o.rotation = m_shape.rotation;
    o.data = m_shape.shape;
    return recentred(std::move(o));
}

void DrawTool::showShape(ToolContext& c) {
    // With the id of the previous line, the preview appears instead of it.
    c.canvas.setPreview({shapeObject(m_shape.usesPreviousLine && m_line ? m_line->id : m_shapeId)});
}

// ---- the end

void DrawTool::release(const PointerEvent& e, ToolContext& c) {
    // The pen reports no pressure any more, so the last point only counts if it is somewhere else.
    const bool shape = m_state == State::Shape;
    if (!shape && e.board != m_last.board) {
        m_stroke->add({e.board, m_lastPressure, e.hasPressure, e.timeUs});
        m_path << e.board;
    } else if (shape && e.board != m_last.board) {
        adjust(e);
    }
    const ObjectPtr stroke = m_stroke->finish();
    if (stroke) {
        c.session.document().apply({label("Draw"), {{nullptr, stroke}}, {}, {}});
        if (shape) applyShape(stroke, e, c);
        else applyStroke(stroke, c);
    }
    c.canvas.setLive(nullptr);
    if (shape) c.canvas.setPreview({});
    if (!shape && stroke) remember(c.session.document().object(stroke->id), e.timeUs, c.canvas.view().zoom);
    stop();
}

void DrawTool::applyStroke(const ObjectPtr& stroke, ToolContext& c) {
    if (!c.settings.scribbleToErase() || m_pen.texture == Texture::Highlighter) return;
    Document& doc = c.session.document();
    const ObjectPtr scribble = doc.object(stroke->id);
    if (!scribble) return;
    const auto ids = m_services.scribble->detect(*scribble, doc, c.settings.scribbleSensitivity());
    if (!ids) return;
    auto* live = dynamic_cast<ILiveSession*>(&c.session);
    Command erase{label("Scribble to erase"), {}, {}, {}};
    for (const ObjectId& id : *ids)
        if (const ObjectPtr o = doc.object(id); o && id != stroke->id && (!live || !live->isLockedByOther(id)))
            erase.changes << Change{o, nullptr};
    if (erase.changes.isEmpty()) return;
    erase.changes << Change{scribble, nullptr};
    doc.apply(erase);
}

void DrawTool::applyShape(const ObjectPtr& stroke, const PointerEvent& e, ToolContext& c) {
    Document& doc = c.session.document();
    const ObjectPtr drawn = doc.object(stroke->id);
    if (!drawn) return;
    Object shape = *shapeObject(m_shapeId);
    shape.z = drawn->z;
    const ObjectPtr clean = makeObject(std::move(shape));
    Command replace{label("Shape"), {{drawn, nullptr}, {nullptr, clean}}, {}, {}};
    if (m_shape.usesPreviousLine && m_line)
        if (const ObjectPtr line = doc.object(m_line->id)) replace.changes << Change{line, nullptr};
    doc.apply(replace);
    remember(doc.object(m_shapeId), e.timeUs, c.canvas.view().zoom);
}

void DrawTool::remember(const ObjectPtr& o, qint64 endedUs, double zoom) {
    m_line.reset();
    if (!o) return;
    QPointF from, to;
    if (const auto* s = o->as<ShapeData>()) {
        if (s->kind != ShapeKind::Line || (s->headStart && s->headEnd) || s->vertices.size() < 2) return;
        const QTransform t = worldTransform(*o);
        from = t.map(s->vertices.first());
        to = t.map(s->vertices.last());
    } else {
        if (m_path.size() < 2) return;
        from = m_path.first();
        to = m_path.last();
        const QPointF d = to - from;
        const double l = length(d);
        if (l * zoom < StraightMinPx) return;
        double drawn = 0;
        for (qsizetype i = 1; i < m_path.size(); ++i) {
            const QPointF p = m_path[i] - from;
            if (std::abs(d.x() * p.y() - d.y() * p.x()) > StraightDeviation * l * l) return;
            drawn += length(m_path[i] - m_path[i - 1]);
        }
        if (drawn > StraightDetour * l) return;
    }
    m_line = PreviousLine{o->id, from, to, endedUs};
    m_lineRevision = o->revision;
}

}  // namespace wb
