#include "Library.h"
#include "Services.h"
#include <QCoreApplication>

namespace wb {
void installStorage(Services& s) {
    const Paths paths = Paths::detect(QCoreApplication::applicationDirPath());
    auto* settings = s.make<Settings>(paths);
    s.settings = settings;
    s.library = s.make<Library>(paths, *settings);
}
}  // namespace wb
