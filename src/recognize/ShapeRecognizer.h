#pragma once
#include "Recognize.h"

namespace wb {

class ShapeRecognizer final : public IShapeRecognizer {   // no state, usable from any thread
public:
    std::optional<RecognizedShape> recognize(const QVector<QPointF>& world, const PenProfile&, qint64 endUs,
                                             const std::optional<PreviousLine>&) const override;
    RecognizedShape adjust(const RecognizedShape& start, QPointF holdPos, QPointF pen,
                           bool keepProportions) const override;
};

}  // namespace wb
