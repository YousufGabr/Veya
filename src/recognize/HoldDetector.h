#pragma once
#include "Recognize.h"
#include <deque>

namespace wb {

class HoldDetector final : public IHoldDetector {
public:
    void reset() override;
    void add(QPointF screen, qint64 timeUs) override;
    qint64 holdAtUs() const override;

private:
    struct Sample { QPointF pos; qint64 time; };
    std::deque<Sample> m_recent;   // the points since the pen came to rest, at most HoldTimeUs of them
    QPointF m_step;                // last position that counted as movement
    double m_travel = 0;
    qint64 m_stillSince = 0;
    bool m_started = false;
};

}  // namespace wb
