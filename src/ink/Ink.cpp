#include "InkGeometry.h"
#include "Services.h"
#include "StrokeBuilder.h"

namespace wb {
void installInk(Services& s) {
    s.ink = s.make<ink::Geometry>();
    s.newStroke = [] { return std::make_unique<ink::StrokeBuilder>(); };
}
}  // namespace wb
