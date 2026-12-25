#include "WinTabSwitch.h"
#include <private/qguiapplication_p.h>
#include <qpa/qplatformintegration.h>

namespace wb {
static QNativeInterface::Private::QWindowsApplication* windowsApplication() {
    return dynamic_cast<QNativeInterface::Private::QWindowsApplication*>(QGuiApplicationPrivate::platformIntegration());
}
bool winTabEnabled() {
    const auto* a = windowsApplication();
    return a && a->isWinTabEnabled();
}
bool setWinTabEnabled(bool on) {
    auto* a = windowsApplication();
    if (!a) return !on;
    return a->isWinTabEnabled() == on || a->setWinTabEnabled(on);
}
}  // namespace wb
