#include "TabletSim.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <qpa/qwindowsysteminterface.h>

namespace wbtest {
static std::unique_ptr<QPointingDevice> makeDevice(QPointingDevice::PointerType type, qint64 id) {
    using C = QInputDevice::Capability;
    auto d = std::make_unique<QPointingDevice>(QStringLiteral("simulated pen"), id, QInputDevice::DeviceType::Stylus, type,
        C::Position | C::Pressure | C::Hover | C::MouseEmulation | C::XTilt | C::YTilt, 1, 3, QString(),
        QPointingDeviceUniqueId::fromNumericId(id));
    QWindowSystemInterface::registerInputDevice(d.get());
    return d;
}
TabletSim::TabletSim(QWindow* w)
    : m_window(w), m_pen(makeDevice(QPointingDevice::PointerType::Pen, 0x7001)),
      m_eraser(makeDevice(QPointingDevice::PointerType::Eraser, 0x7002)), m_device(m_pen.get()) {
    QElapsedTimer t; t.start();
    m_time = t.msecsSinceReference();
}
TabletSim::~TabletSim() = default;
void TabletSim::setEraser(bool e) { m_device = e ? m_eraser.get() : m_pen.get(); }
void TabletSim::proximity(bool near) {
    QWindowSystemInterface::handleTabletEnterLeaveProximityEvent(m_window, ulong(m_time += 5), m_device, near);
    QCoreApplication::processEvents();
}
void TabletSim::send(QPointF p, double pressure) {
    QWindowSystemInterface::handleTabletEvent(m_window, ulong(m_time += 5), m_device, p, m_window->mapToGlobal(p),
                                              m_buttons, pressure, 0, 0, 0, 0, 0, Qt::NoModifier);
    QCoreApplication::processEvents();
}
void TabletSim::hover(QPointF p, Qt::MouseButtons side) { m_buttons = side; send(p, 0); m_buttons = {}; }
void TabletSim::press(QPointF p, double pressure, Qt::MouseButton b) { m_buttons = b; send(p, pressure); }
void TabletSim::move(QPointF p, double pressure) { send(p, pressure); }
void TabletSim::release(QPointF p) { m_buttons = {}; send(p, 0); }
void TabletSim::stroke(const QList<QPointF>& v, double from, double to) {
    for (qsizetype i = 0; i < v.size(); ++i) {
        const double f = v.size() > 1 ? double(i) / double(v.size() - 1) : 0, p = from + (to - from) * f;
        if (i == 0) press(v[i], p); else move(v[i], p);
    }
    if (!v.isEmpty()) release(v.last());
}
}  // namespace wbtest
