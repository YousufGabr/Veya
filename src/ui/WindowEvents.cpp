#include "WindowEvents.h"
#include <QGuiApplication>
#include <QMouseEvent>
#include <QPointingDevice>
#include <QQuickItem>
#include <QTabletEvent>
#include <QTouchEvent>
#include <algorithm>

namespace wb {
namespace {
bool overPanel(QQuickItem* item, QPointF scene) {
    const auto children = item->childItems();
    return std::any_of(children.begin(), children.end(), [&](QQuickItem* c) {
        return c->isVisible() && ((c->property("blocksCanvas").toBool() && c->contains(c->mapFromScene(scene))) || overPanel(c, scene));
    });
}
}  // namespace

void WindowEvents::attach(QQuickWindow* w) {
    // At the application, because the router listens there and keeps what happens on the canvas for itself.
    // The filter installed last is asked first; the router installs its own when it is created.
    qApp->removeEventFilter(this);
    m_window = w;
    if (w) qApp->installEventFilter(this);
}

std::optional<QPointF> WindowEvents::canvasPointer() const {
    return m_window && m_pointer && !overPanel(m_window->contentItem(), *m_pointer) ? m_pointer : std::nullopt;
}

bool WindowEvents::typing() const {
    const QQuickItem* i = m_window ? m_window->activeFocusItem() : nullptr;
    return i && (i->inherits("QQuickTextInput") || i->inherits("QQuickTextEdit")) && !i->property("readOnly").toBool();
}

bool WindowEvents::focusInPopup() const {
    for (const QQuickItem* i = m_window ? m_window->activeFocusItem() : nullptr; i; i = i->parentItem())
        if (i->inherits("QQuickOverlay")) return true;
    return false;
}

void WindowEvents::opened(bool dialog) {
    if (!dialog) { ++m_popups; return; }
    ++m_dialogs;
    emit dialogOpenChanged();
}
void WindowEvents::closed(bool dialog) {
    if (!dialog) { m_popups = std::max(0, m_popups - 1); return; }
    m_dialogs = std::max(0, m_dialogs - 1);
    emit dialogOpenChanged();
}

void WindowEvents::setCanvasPressed(bool v) {
    if (v == m_canvasPressed) return;
    m_canvasPressed = v;
    emit canvasPressedChanged();
}
void WindowEvents::press(QPointF scene) {
    setCanvasPressed(!overPanel(m_window->contentItem(), scene));
    emit pressed(scene);
}

bool WindowEvents::eventFilter(QObject* o, QEvent* ev) {
    if (o != m_window) return false;
    switch (ev->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:
    case QEvent::MouseButtonRelease:
    case QEvent::MouseMove: {
        const auto* e = static_cast<QMouseEvent*>(ev);
        const bool pen = e->pointingDevice() && e->pointingDevice()->type() == QInputDevice::DeviceType::Stylus;
        if (pen || e->source() == Qt::MouseEventNotSynthesized) m_last = pen ? Device::Pen : Device::Mouse;
        m_pointer = e->scenePosition();
        if (ev->type() == QEvent::MouseButtonRelease) { if (e->buttons() == Qt::NoButton) setCanvasPressed(false); }
        else if (ev->type() != QEvent::MouseMove) press(e->scenePosition());
        break;
    }
    case QEvent::TabletPress:
    case QEvent::TabletMove:
    case QEvent::TabletRelease: {
        const auto* e = static_cast<QTabletEvent*>(ev);
        m_last = Device::Pen;
        m_pointer = e->position();
        if (ev->type() == QEvent::TabletPress) press(e->position());
        else if (e->buttons() == Qt::NoButton) setCanvasPressed(false);
        break;
    }
    case QEvent::TouchBegin: {
        const auto* e = static_cast<QTouchEvent*>(ev);
        if (!e->points().isEmpty()) press(e->points().first().scenePosition());
        break;
    }
    case QEvent::TouchEnd:
    case QEvent::TouchCancel:
    case QEvent::FocusOut: setCanvasPressed(false); break;
    case QEvent::Leave: m_pointer.reset(); break;
    case QEvent::KeyPress:
        if (keys && keys(*static_cast<QKeyEvent*>(ev))) { ev->accept(); return true; }
        break;
    default: break;
    }
    return false;
}
}  // namespace wb
