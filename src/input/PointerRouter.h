// Sends mouse, pen and touch to the right tool. Every press gets one target, the interface or a tool, and
// keeps it until release. Mouse, pen and touch are followed separately, so they can work at the same time.
#pragma once
#include "PenNative.h"
#include "Services.h"
#include <QElapsedTimer>
#include <QPointer>
#include <map>

class QMouseEvent;
class QTabletEvent;
class QTouchEvent;
class QWheelEvent;
class QKeyEvent;
class QQuickItem;
class QPointingDevice;

namespace wb {

class PointerRouter final : public IPointerRouter {
    Q_OBJECT
public:
    explicit PointerRouter(Services&);
    ~PointerRouter() override;
    void attach(QQuickWindow*, ToolContext*) override;
    ToolId tool(Device) const override;
    void setTool(Device, ToolId, QVariantMap options) override;
    QVariantMap toolOptions(Device) const override;
    Device lastUiDevice() const override { return m_lastUi; }
    bool tabletSeen() const override { return m_tabletSeen; }
    bool cancelGesture() override;

    // Replaces the real switch in tests.
    struct InputSystem {
        std::function<bool()> winTab;
        std::function<bool(bool)> setWinTab;
    };
    void setInputSystem(InputSystem);

private:
    enum class State { None, Ui, Tool, Ignored };
    struct Contact {                            // one press until its release
        State state = State::None;
        std::shared_ptr<ITool> tool;
        ToolId id = ToolId::Select;
        QVariantMap options;
        PointerEvent last;
        Qt::MouseButton button = Qt::LeftButton;
        const QPointingDevice* source = nullptr;
        bool alsoUi = false;                    // an open popup sees the press too, so that it closes
    };
    struct Mode { ToolId tool; bool own = true, nothing = false, lasso = false; };
    struct Filter final : QObject {
        std::function<bool(QObject*, QEvent*)> f;
        bool eventFilter(QObject* o, QEvent* e) override { return f(o, e); }
    };

    bool appEvent(QObject*, QEvent*);
    bool windowEvent(QEvent*);
    bool onTablet(QTabletEvent*);
    bool onMouse(QMouseEvent*);
    bool onPenMouse(QMouseEvent*);
    bool onTouch(QTouchEvent*);
    bool onWheel(QWheelEvent*);
    bool onKey(QKeyEvent*);

    // ---- gestures
    Mode mode(Device, QPointF screen) const;
    QVariantMap optionsOf(Device, const Mode&) const;
    std::shared_ptr<ITool> get(Device, ToolId);
    void start(Contact&, Device, ToolId, const QVariantMap& options, PointerEvent);
    void send(Contact&, PointerEvent);
    void end(Contact&, PointerEvent);
    void cancel(Contact&);
    void finish(Contact&);                      // focus lost and similar: keeps what was drawn
    void finishAll();
    bool toolActive() const;
    bool usedByContact(const std::shared_ptr<ITool>&) const;
    void hover(const PointerEvent&);
    void refreshHover();
    void clearHover();
    void showCursor(std::optional<QCursor>);

    // ---- pen
    void penSeen();
    void penLeft();
    void setSideButtons();
    void sideButtonPressed(int button);
    bool nearPen(QPointF scene) const;
    bool isFromPen(const QMouseEvent*) const;
    void applyTabletInput();
    void switchToWinTab();

    // ---- interface
    bool blocked(QPointF scene) const;
    bool popupOpen() const;
    bool typing() const;
    PointerEvent point(Device, Phase, QPointF scene, Qt::KeyboardModifiers, quint64 timeMs) const;

    Services& m_services;
    InputSystem m_system;
    PenNative m_native;
    Filter m_filter;
    QPointer<QQuickWindow> m_window;
    ToolContext* m_context = nullptr;
    std::map<Device, ToolId> m_tool;
    std::map<Device, QVariantMap> m_options;
    std::map<std::pair<Device, ToolId>, std::shared_ptr<ITool>> m_tools;
    Contact m_mouse, m_pen, m_touch;
    Device m_lastUi = Device::Mouse, m_lastCanvas = Device::Mouse;
    bool m_space = false;
    bool m_lassoed = false;                     // the pen selected something although its tool is another one
    QMetaObject::Connection m_selectionChanged;

    std::shared_ptr<ITool> m_hoverTool;
    std::optional<PointerEvent> m_hoverEvent;   // set while a pointer is above the canvas
    std::optional<QCursor> m_cursor;

    bool m_tabletSeen = false, m_penNear = false, m_winTabTried = false, m_winTabPending = false;
    QPointF m_penPos;
    QElapsedTimer m_lastTablet, m_lastTouch;
    Qt::MouseButtons m_penButtons;
    bool m_nativeSide = false, m_middleSide = false;  // side buttons that do not come with the pen's own events
    bool m_side1 = false, m_side2 = false, m_penOverUi = true;
    int m_zeroPressure = 0;
    QSet<const QPointingDevice*> m_ignoredPens; // until they are lifted
    enum class Via { None, Qt, Windows } m_penUiVia = Via::None;  // who makes the mouse events of a pen press on the interface
    bool m_lastPenUi = false, m_lastTouchUi = false;

    quint64 m_mouseClickTime = 0, m_penTapTime = 0;
    QPointF m_mouseClickPos, m_penTapPos, m_penPressPos;
    quint64 m_penPressTime = 0;

    QList<QPointF> m_fingers;
    bool m_navigating = false;
    QElapsedTimer m_touchpadAge;
};

}  // namespace wb
