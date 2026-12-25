// The tools of this module.
#pragma once
#include "Actions.h"

namespace wb::edit {
std::unique_ptr<ITool> makeSelectTool(Actions&);
std::unique_ptr<ITool> makeEraseTool(Actions&);
std::unique_ptr<ITool> makeShapeTool(Actions&, bool arrow);
}  // namespace wb::edit
