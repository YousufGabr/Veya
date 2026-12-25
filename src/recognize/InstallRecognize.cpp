#include "HoldDetector.h"
#include "ScribbleDetector.h"
#include "Services.h"
#include "ShapeRecognizer.h"

namespace wb {
void installRecognize(Services& s) {
    s.shapes = s.make<ShapeRecognizer>();
    s.scribble = s.make<ScribbleDetector>();
    s.newHold = [] { return std::make_unique<HoldDetector>(); };
}
}  // namespace wb
