// Time this module needs for one pen event, until the canvas has been told. The canvas, ink and recognition
// are replaced by empty ones, because they are not part of this module.
#include "Recorder.h"
#include <QElapsedTimer>
#include <algorithm>
using namespace wb;
using namespace wbtest;
struct Ink final : IStrokeBuilder {
    void begin(const PenProfile&, double) override { l = {}; }
    void add(const RawSample& s) override { l.stroke.points << InkPoint{float(s.pos.x()), float(s.pos.y()), float(s.pressure)}; }
    const LiveInk& live() const override { return l; }
    ObjectPtr finish() override { Object o; o.data = l.stroke; return makeObject(o); }
    void cancel() override { l = {}; }
    LiveInk l;
};
class T : public QObject {
    Q_OBJECT
private slots:
    void penEvents() {
        TestBoard b;
        b.services.newStroke = [] { return std::make_unique<Ink>(); };
        // A lot of interface above the canvas.
        QQmlComponent c(b.view.engine());
        c.setData("import QtQuick\nItem { anchors.fill: parent; Repeater { model: 400; Rectangle { property bool blocksCanvas: true; x: index; y: 580; width: 8; height: 8 } } }", {});
        std::unique_ptr<QObject> ui(c.createWithInitialProperties({{QStringLiteral("parent"), QVariant::fromValue(b.view.rootObject())}}));
        QVERIFY(ui);
        QPointingDevice device(QStringLiteral("pen"), 77, QInputDevice::DeviceType::Stylus, QPointingDevice::PointerType::Pen,
                               QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 3);
        const auto run = [&](const char* what, int n, qreal pressure) {
            QList<double> ms;
            QElapsedTimer t;
            for (int i = 0; i < n; ++i) {
                const QPointF p(100 + (i % 500), 100 + i % 97);
                QTabletEvent e(QEvent::TabletMove, &device, p, b.view.mapToGlobal(p), pressure, 0, 0, 0, 0, 0, Qt::NoModifier, Qt::NoButton,
                               pressure > 0 ? Qt::LeftButton : Qt::NoButton);
                e.setTimestamp(quint64(1000 + i * 5));
                t.start();
                QCoreApplication::sendEvent(&b.view, &e);
                ms << t.nsecsElapsed() / 1e6;
            }
            std::sort(ms.begin(), ms.end());
            qInfo("%s: median %.4f ms, 99%% %.4f ms, worst %.4f ms", what, ms[n / 2], ms[n * 99 / 100], ms.last());
            return ms[n * 99 / 100];
        };
        QVERIFY(run("hovering", 5000, 0) < 2);
        QVERIFY(run("drawing 20,000 points in one stroke", 20000, 0.5) < 2);
    }
};
WB_TEST_MAIN(T)
#include "test_speed.moc"
