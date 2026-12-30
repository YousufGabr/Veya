// Implemented by module "recognize" (P03).
#pragma once
#include "Document.h"

namespace wb {

struct RecognizedShape {
    ShapeData shape;           // relative to origin, unrotated
    QPointF origin;
    double rotation = 0;
    bool usesPreviousLine = false;  // the previous line is part of it and has to be removed
};
struct PreviousLine {
    ObjectId id;
    QPointF from, to;
    qint64 endedUs = 0;
};

class IHoldDetector {
public:
    virtual ~IHoldDetector() = default;
    virtual void reset() = 0;
    virtual void add(QPointF screen, qint64 timeUs) = 0;
    virtual qint64 holdAtUs() const = 0;  // when to trigger if nothing moves; -1 = not ready
};
class IShapeRecognizer {
public:
    virtual ~IShapeRecognizer() = default;
    virtual std::optional<RecognizedShape> recognize(const QVector<QPointF>& world, const PenProfile&,
                                                     qint64 endUs, const std::optional<PreviousLine>&) const = 0;
    // The pen moved on while it is held down. steps: only angles in steps of 45 degrees (Shift).
    virtual RecognizedShape adjust(const RecognizedShape& start, QPointF holdPos, QPointF pen,
                                   bool steps) const = 0;
};
class IScribbleDetector {
public:
    virtual ~IScribbleDetector() = default;
    // Ids to delete (never the scribble itself, never images or PDF pages), or nullopt.
    virtual std::optional<QVector<ObjectId>> detect(const Object& stroke, const Document&,
                                                    ScribbleSensitivity = ScribbleSensitivity::Normal) const = 0;
};

}  // namespace wb
