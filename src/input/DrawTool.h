// Draws with the selected pen. Holding still at the end turns the drawing into a clean shape; scribbling
// over objects deletes them.
#pragma once
#include "Services.h"
#include <QElapsedTimer>
#include <QTimer>

namespace wb {

class DrawTool final : public ITool {
public:
    explicit DrawTool(Services&);
    void event(const PointerEvent&, ToolContext&) override;
    void cancel(ToolContext&) override;
    QCursor cursor() const override;      // a dot like the pen's line; hidden while drawing

private:
    enum class State { Idle, Drawing, Shape };
    void press(const PointerEvent&, ToolContext&);
    void move(const PointerEvent&, ToolContext&);
    void release(const PointerEvent&, ToolContext&);
    void add(const PointerEvent&, ToolContext&);
    void waitForHold();
    void timeout();
    void held(qint64 atUs, ToolContext&);
    bool adjust(const PointerEvent&);
    void showShape(ToolContext&);
    void applyStroke(const ObjectPtr&, ToolContext&);
    void applyShape(const ObjectPtr& stroke, const PointerEvent&, ToolContext&);
    void remember(const ObjectPtr&, qint64 endedUs, double zoom);
    ObjectPtr shapeObject(ObjectId) const;
    void stop();
    void updateDot(const ToolContext&);

    Services& m_services;
    std::unique_ptr<IStrokeBuilder> m_stroke;
    std::unique_ptr<IHoldDetector> m_hold;
    State m_state = State::Idle;
    ToolContext* m_context = nullptr;   // only during a gesture
    PenProfile m_pen;
    QVector<QPointF> m_path;            // board positions as they arrived
    PointerEvent m_last;
    double m_lastPressure = 0.5;

    QTimer m_timer;
    int m_confirming = 0;               // the time is over; waiting shortly for events still in the queue
    QElapsedTimer m_confirmAge;
    qint64 m_triedAt = -1;              // this hold was already tried and is no shape
    RecognizedShape m_start, m_shape;   // as recognized, and as adjusted since
    QPointF m_holdPos, m_holdScreen;    // where the pen was when the hold began to count
    bool m_adjusting = false;
    ObjectId m_shapeId;
    bool m_straight = false;            // begun with Shift: a straight line from the start

    std::optional<PreviousLine> m_line; // the last straight line, for arrows drawn in two strokes
    quint32 m_lineRevision = 0;
    bool m_lineCounts = false;          // the current stroke began soon enough after it

    QCursor m_dot{Qt::CrossCursor};
    QVector<double> m_dotLooks;         // what the dot was made from
};

}  // namespace wb
