// Stand-in: recognizes nothing.
#include "Services.h"
namespace wb {
namespace {
struct Hold final : IHoldDetector {
    void reset() override {}
    void add(QPointF, qint64) override {}
    qint64 holdAtUs() const override { return -1; }
};
struct Shapes final : IShapeRecognizer {
    std::optional<RecognizedShape> recognize(const QVector<QPointF>&, const PenProfile&, qint64,
                                             const std::optional<PreviousLine>&) const override { return {}; }
    RecognizedShape adjust(const RecognizedShape& s, QPointF, QPointF, bool) const override { return s; }
};
struct Scribble final : IScribbleDetector {
    std::optional<QVector<ObjectId>> detect(const Object&, const Document&, ScribbleSensitivity) const override { return {}; }
};
}  // namespace
void installRecognize(Services& s) {
    s.shapes = s.make<Shapes>();
    s.scribble = s.make<Scribble>();
    s.newHold = [] { return std::make_unique<Hold>(); };
}
}  // namespace wb
