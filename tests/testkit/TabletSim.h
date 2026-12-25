// Simulated tablet input. It enters Qt where the Windows plugin does, so filters, grabs and synthesized
// mouse events behave as with a real pen.
#pragma once
#include <QPointF>
#include <QPointingDevice>
#include <QWindow>
#include <memory>

namespace wbtest {
class TabletSim {
public:
    explicit TabletSim(QWindow* window);
    ~TabletSim();
    void setEraser(bool);                        // turn the pen around
    void proximity(bool near);
    void hover(QPointF windowPos, Qt::MouseButtons sideButtons = {});
    void press(QPointF windowPos, double pressure = 0.5, Qt::MouseButton button = Qt::LeftButton);
    void move(QPointF windowPos, double pressure = 0.5);
    void release(QPointF windowPos);
    void stroke(const QList<QPointF>& windowPos, double pressureFrom = 0.5, double pressureTo = 0.5);
    void advance(qint64 ms) { m_time += ms; }    // time between events; 5 ms by default
private:
    void send(QPointF, double pressure);
    QWindow* m_window;
    std::unique_ptr<QPointingDevice> m_pen, m_eraser;
    QPointingDevice* m_device;
    Qt::MouseButtons m_buttons;
    qint64 m_time;
};
}  // namespace wbtest
