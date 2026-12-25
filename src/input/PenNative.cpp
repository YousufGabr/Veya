#include "PenNative.h"
#include <QCoreApplication>
#include <QWindow>
#include <qt_windows.h>

namespace wb {
namespace {
PenNative::Source currentSource() {
    INPUT_MESSAGE_SOURCE s{};
    if (!GetCurrentInputMessageSource(&s)) return PenNative::Source::Unknown;
    switch (s.deviceType) {
    case IMDT_MOUSE: return PenNative::Source::Mouse;
    case IMDT_TOUCHPAD: return PenNative::Source::Touchpad;
    case IMDT_TOUCH: return PenNative::Source::Touch;
    case IMDT_PEN: return PenNative::Source::Pen;
    default: return PenNative::Source::Unknown;
    }
}
// Values of tpcshrd.h, which not every Windows SDK installs.
constexpr UINT_PTR DisablePressAndHold = 0x1, DisablePenTapFeedback = 0x8, DisablePenBarrelFeedback = 0x10,
                   DisableFlicks = 0x10000, DisableFlickFallbackKeys = 0x100000;
}  // namespace

PenNative::PenNative() { QCoreApplication::instance()->installNativeEventFilter(this); }
PenNative::~PenNative() { if (auto* a = QCoreApplication::instance()) a->removeNativeEventFilter(this); }

void PenNative::disablePressAndHold(QWindow* w) {
    if (!w || !w->handle() || QGuiApplication::platformName() != u"windows") return;
    const HWND h = HWND(w->winId());
    SetPropW(h, L"MicrosoftTabletPenServiceProperty",
             HANDLE(DisablePressAndHold | DisablePenTapFeedback | DisablePenBarrelFeedback | DisableFlicks | DisableFlickFallbackKeys));
    BOOL off = FALSE;
    for (const auto f : {FEEDBACK_PEN_BARRELVISUALIZATION, FEEDBACK_PEN_TAP, FEEDBACK_PEN_DOUBLETAP, FEEDBACK_PEN_PRESSANDHOLD, FEEDBACK_PEN_RIGHTTAP})
        SetWindowFeedbackSetting(h, f, 0, sizeof off, &off);
}

bool PenNative::nativeEventFilter(const QByteArray&, void* message, qintptr*) {
    const auto* m = static_cast<const MSG*>(message);
    switch (m->message) {
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
        m_wheel = currentSource();
        m_wheelAge.start();
        break;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
        m_button = currentSource();
        m_buttonAge.start();
        break;
    case WM_POINTERENTER:
    case WM_POINTERUPDATE:
    case WM_POINTERDOWN:
    case WM_POINTERUP:
    case WM_POINTERLEAVE: {
        const UINT32 id = GET_POINTERID_WPARAM(m->wParam);
        POINTER_INPUT_TYPE type = PT_POINTER;
        if (!GetPointerType(id, &type) || type != PT_PEN) break;
        POINTER_PEN_INFO info{};
        const bool side = m->message != WM_POINTERLEAVE && GetPointerPenInfo(id, &info) && (info.penFlags & PEN_FLAG_BARREL);
        if (side == m_side) break;
        m_side = side;
        if (onSideButton) onSideButton(side);
        break;
    }
    default: break;
    }
    return false;
}
}  // namespace wb
