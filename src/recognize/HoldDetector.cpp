#include "HoldDetector.h"
#include "RecognizeGeometry.h"
#include "RecognizeTuning.h"

namespace wb {
using namespace tuning;

void HoldDetector::reset() { *this = HoldDetector(); }

void HoldDetector::add(QPointF p, qint64 time) {
    if (!std::isfinite(p.x()) || !std::isfinite(p.y())) return;
    if (!m_started) { m_started = true; m_step = p; m_stillSince = time; }
    if (const double d = geo::dist(p, m_step); d >= HoldTravelStep) { m_travel += d; m_step = p; }

    m_recent.push_back({p, time});
    while (m_recent.size() > 1 && time - m_recent.front().time > HoldTimeUs) m_recent.pop_front();
    // Leave out the oldest points until all the others are near their average: since then the pen is still.
    for (;;) {
        QPointF mean;
        for (const auto& s : m_recent) mean += s.pos;
        mean /= double(m_recent.size());
        bool still = true;
        for (const auto& s : m_recent) still = still && geo::dist(s.pos, mean) <= HoldRadius;
        if (still) break;
        m_recent.pop_front();
        m_stillSince = m_recent.front().time;
    }
}

qint64 HoldDetector::holdAtUs() const {
    return m_started && m_travel >= HoldMinTravel ? m_stillSince + HoldTimeUs : -1;
}

}  // namespace wb
