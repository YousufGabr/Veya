// The real path: Windows' synthetic pen -> Windows Ink -> Qt -> router -> stroke. Needs a visible window in front.
#include "Recorder.h"
#include <QSignalSpy>
#include <qt_windows.h>
using namespace wb;
using namespace wbtest;

class SystemPen {
public:
    explicit SystemPen(QWindow& w) : m_window(w), m_device(CreateSyntheticPointerDevice(PT_PEN, 1, POINTER_FEEDBACK_NONE)) {}
    ~SystemPen() { if (m_device) DestroySyntheticPointerDevice(m_device); }
    bool ok() const { return m_device; }
    bool send(QPointF local, double pressure, UINT32 change, bool contact, UINT32 penFlags = 0, bool inRange = true) {
        POINTER_TYPE_INFO i{};
        i.type = PT_PEN;
        auto& p = i.penInfo;
        POINT at{0, 0};
        ClientToScreen(HWND(m_window.winId()), &at);
        const double f = m_window.devicePixelRatio();
        p.pointerInfo.pointerType = PT_PEN;
        p.pointerInfo.ptPixelLocation = {at.x + LONG(std::lround(local.x() * f)), at.y + LONG(std::lround(local.y() * f))};
        p.pointerInfo.pointerFlags = change | (inRange ? POINTER_FLAG_INRANGE : 0) | (contact ? POINTER_FLAG_INCONTACT | POINTER_FLAG_FIRSTBUTTON : 0);
        // Never into somebody else's window.
        if (GetAncestor(WindowFromPoint(p.pointerInfo.ptPixelLocation), GA_ROOT) != HWND(m_window.winId())) {
            qWarning("the test window is covered");
            return false;
        }
        p.penMask = PEN_MASK_PRESSURE;
        p.pressure = UINT32(std::lround(pressure * 1024));
        p.penFlags = penFlags;
        const bool sent = InjectSyntheticPointerInput(m_device, &i, 1);
        if (!sent) qWarning("InjectSyntheticPointerInput: error %lu", GetLastError());
        QTest::qWait(8);
        return sent;
    }
    bool stroke(QPointF a, QPointF b, double from, double to, UINT32 flags = 0, int n = 40) {
        bool ok = send(a, 0, POINTER_FLAG_UPDATE, false, flags & ~UINT32(PEN_FLAG_ERASER)) && send(a, from, POINTER_FLAG_DOWN, true, flags);
        for (int i = 1; i <= n && ok; ++i) ok = send(a + (b - a) * i / n, from + (to - from) * i / n, POINTER_FLAG_UPDATE, true, flags);
        return ok && send(b, 0, POINTER_FLAG_UP, false, flags) && send(b, 0, POINTER_FLAG_UPDATE, false, 0);
    }
    void leave(QPointF p) { send(p, 0, POINTER_FLAG_UPDATE, false, 0, false); }
private:
    QWindow& m_window;
    HSYNTHETICPOINTERDEVICE m_device;
};

// Everything that reaches the window, for the report.
struct Spy final : QObject {
    int tablet = 0, qtMouse = 0, systemMouse = 0, plainMouse = 0;
    bool eventFilter(QObject* o, QEvent* e) override {
        if (!o->isWindowType()) return false;
        if (e->type() == QEvent::TabletPress) ++tablet;
        if (e->type() == QEvent::MouseButtonPress) {
            const auto* m = static_cast<QMouseEvent*>(e);
            if (m->source() != Qt::MouseEventNotSynthesized) ++systemMouse;
            else if (m->pointingDevice()->type() == QInputDevice::DeviceType::Stylus) ++qtMouse;
            else ++plainMouse;
        }
        return false;
    }
};

class T : public QObject {
    Q_OBJECT
private slots:
    void windowsInk() {
        TestBoard b({}, {}, {800, 600}, false);
        b.view.setFlag(Qt::WindowStaysOnTopHint);
        b.view.setPosition(200, 150);
        b.view.show();
        b.view.raise();
        b.view.requestActivate();
        QVERIFY(QTest::qWaitForWindowExposed(&b.view));
        QTest::qWait(300);
        b.panel()->setVisible(true);
        Spy spy;
        qApp->installEventFilter(&spy);
        QSignalSpy seen(b.services.router, &IPointerRouter::penButtonSeen);
        QSignalSpy message(b.services.router, &IPointerRouter::message);
        SystemPen pen(b.view);
        QVERIFY(pen.ok());
        QVERIFY(pen.stroke({200, 200}, {500, 260}, 0.1, 0.9));
        QTRY_COMPARE(b.doc().count(), 1);
        const ObjectPtr o = b.doc().inOrder().first();
        const auto& points = o->as<StrokeData>()->points;
        QSet<int> levels;
        for (const auto& p : points) levels.insert(qRound(p.pressure * 1000));
        qInfo("%lld points, pressure %.3f to %.3f, %lld different values; presses: tablet %d, Qt mouse %d, Windows mouse %d, plain mouse %d",
              qlonglong(points.size()), points.first().pressure, points.last().pressure, qlonglong(levels.size()), spy.tablet, spy.qtMouse, spy.systemMouse, spy.plainMouse);
        QVERIFY(points.first().pressure < 0.2f && points.last().pressure > 0.8f);
        QVERIFY(levels.size() > 20);
        QVERIFY(std::abs(worldBounds(*o).width() - 300) < 12);
        QVERIFY(b.services.router->tabletSeen());

        // On a button: one click, nothing on the canvas.
        spy.tablet = spy.qtMouse = spy.systemMouse = spy.plainMouse = 0;
        QVERIFY(pen.stroke({770, 30}, {771, 30}, 0.5, 0.5, 0, 2));
        QTRY_COMPARE(b.panel()->property("clicks").toInt(), 1);   // Windows delivers with a delay
        QTest::qWait(50);
        qInfo("on a button: tablet %d, Qt mouse %d, Windows mouse %d, plain mouse %d", spy.tablet, spy.qtMouse, spy.systemMouse, spy.plainMouse);
        QCOMPARE(b.panel()->property("clicks").toInt(), 1);
        QCOMPARE(b.doc().count(), 1);
        QCOMPARE(b.services.router->lastUiDevice(), Device::Pen);

        // The side button, seen while hovering already, selects.
        QVERIFY(pen.send({350, 230}, 0, POINTER_FLAG_UPDATE, false, PEN_FLAG_BARREL));
        QTRY_COMPARE(seen.count(), 1);
        QVERIFY(pen.stroke({350, 230}, {350, 230}, 0.5, 0.5, PEN_FLAG_BARREL, 2));
        QTRY_COMPARE(b.selection.ids().size(), 1);
        QCOMPARE(seen.count(), 1);
        QCOMPARE(b.doc().count(), 1);

        // The eraser end: the pen leaves and comes back turned around.
        pen.leave({350, 230});
        QTest::qWait(300);
        QVERIFY(pen.stroke({350, 150}, {350, 300}, 0.5, 0.5, PEN_FLAG_INVERTED | PEN_FLAG_ERASER));
        QTRY_VERIFY(b.doc().count() != 1);           // cut in two by the normal eraser, or gone with the stand-in
        while (b.doc().count()) b.doc().apply({{}, {{b.doc().inOrder().first(), nullptr}}, {}, {}});

        // Holding still for longer than Windows' right click takes: still one object.
        pen.leave({350, 300});
        QTest::qWait(300);
        QVERIFY(pen.send({200, 400}, 0, POINTER_FLAG_UPDATE, false));
        QVERIFY(pen.send({200, 400}, 0.5, POINTER_FLAG_DOWN, true));
        // Windows lifts a synthetic pen that is not refreshed.
        for (int i = 0; i < 130; ++i) QVERIFY(pen.send({200.0 + std::min(i, 20) * 5, 400}, 0.5, POINTER_FLAG_UPDATE, true));
        QVERIFY(pen.send({300, 400}, 0, POINTER_FLAG_UP, false));
        QTRY_COMPARE(b.doc().count(), 1);
        QTest::qWait(100);
        QCOMPARE(b.doc().count(), 1);
        const ObjectType kind = b.doc().inOrder().first()->type();
        QVERIFY(kind == ObjectType::Stroke || kind == ObjectType::Shape);   // the real recognizer makes a straight line of it
        pen.leave({300, 400});
        QCOMPARE(message.count(), 0);
    }
};
WB_TEST_MAIN(T)
#include "test_windows_pen.moc"
