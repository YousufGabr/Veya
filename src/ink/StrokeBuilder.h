// From pen movement to a stroke: filter, smoothing behind the tip, curve, prediction.
#pragma once
#include "Curve.h"
#include "Ink.h"

namespace wb::ink {

class StrokeBuilder final : public IStrokeBuilder {
public:
    void begin(const PenProfile&, double zoom) override;
    void add(const RawSample&) override;
    const LiveInk& live() const override { return m_live; }
    ObjectPtr finish() override;
    void cancel() override;

private:
    struct Node { double x, y, pressure, time; };        // px, relative to the first sample; seconds
    struct Curved { Pt p; double along; };               // px; distance from the start of the line
    struct Smooth { Pt p; int reach; };                  // reach: neighbours used on each side

    Smooth smooth(const std::vector<Node>&, qsizetype i) const;
    void rebuild(bool predict);
    void bend(const std::vector<Pt>& line, qsizetype offset, qsizetype first, qsizetype last, double along, std::vector<Curved>& out) const;
    double taper(double along, double total) const;
    InkPoint stored(const Curved&, double total) const;
    bool predictedMove(QPointF& move) const;

    LiveInk m_live;
    double m_zoom = 1, m_taper = 0;                      // m_taper: px, 0 except for Ink
    bool m_active = false;
    // Filter
    qint64 m_lastUs = 0;
    double m_time = 0;
    QPointF m_raw, m_filtered, m_speed;                  // px, px, px/s
    double m_pressure = 0.5;
    std::vector<Node> m_recent;                          // unfiltered, for prediction
    // Line. The first m_smooth.size() nodes have their final smoothed position.
    std::vector<Node> m_nodes;
    std::vector<Pt> m_smooth;
    qsizetype m_bent = 0;                                // curve pieces that are final
    std::vector<Curved> m_waiting;                       // final position, but the thin end may still reach them
    double m_along = 0;                                  // length of the final curve
    std::vector<Node> m_tail;                            // reused memory
    std::vector<Pt> m_line;
    std::vector<Curved> m_curve;
};

}  // namespace wb::ink
