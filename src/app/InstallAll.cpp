#include "Services.h"
namespace wb {
void installAll(Services& s) {
    installStorage(s);
    installInk(s);
    installRecognize(s);
    installText(s);
    installContent(s);
    installRender(s);
    installEdit(s);
    installExport(s);
    installInput(s);
    installCloud(s);
    installUi(s);
}
}  // namespace wb
