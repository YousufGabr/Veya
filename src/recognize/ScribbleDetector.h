#pragma once
#include "RecognizeGeometry.h"
#include "Recognize.h"
#include "RecognizeTuning.h"

namespace wb {

// A line that runs back and forth densely enough to mean erasing.
struct Scribble {
    geo::Points path;              // on the board
    QVector<int> turns;            // indices where it changes direction, with start and end
    double size = 0;               // diagonal of its area
    QVector<QRectF> strips;        // bounds of the parts between a turn and the next but one

    static std::optional<Scribble> from(const geo::Points& path, const tuning::ScribbleLimits&);
    bool contains(QPointF) const;
};

class ScribbleDetector final : public IScribbleDetector {
public:
    std::optional<QVector<ObjectId>> detect(const Object& stroke, const Document&,
                                            ScribbleSensitivity = ScribbleSensitivity::Normal) const override;
};

}  // namespace wb
