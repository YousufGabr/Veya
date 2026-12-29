#include "PointerRouter.h"
#include "DrawTool.h"
#include "PanTool.h"
#include "WinTabSwitch.h"
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPlatformSurfaceEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStyleHints>
#include <algorithm>
#include <cmath>

namespace wb {
namespace {
constexpr double WheelZoom = 1.2;            // per notch
constexpr double WheelPanPx = 100;           // per notch
constexpr double Notch = 120;
constexpr double SamePlacePx = 40;           // a mouse event this close to the pen comes from the pen ...
constexpr double SamePlaceDownPx = 160;      // ... and further while it draws, because the messages lag behind
constexpr double DoubleTapPx = 10;
constexpr int PenRecentMs = 1000;            // Windows' own mouse events follow the pen's within this time
constexpr int TouchpadGestureMs = 400;
constexpr int ZeroPressureEnds = 3;          // events without pressure that end a stroke

double distance(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }
bool isStylus(const QPointingDevice* d) {
    return d && (d->type() == QInputDevice::DeviceType::Stylus || d->type() == QInputDevice::DeviceType::Airbrush
                 || d->type() == QInputDevice::DeviceType::Puck);
}
bool isClass(const QObject* o, const char* name) { return o->inherits(name); }
bool isToolTip(const QQuickItem* popupItem) {
    for (const QObject* o = popupItem; o; o = o->parent()) if (isClass(o, "QQuickToolTip")) return true;
    return false;
}
}  // namespace

PointerRouter::PointerRouter(Services& s) : m_services(s), m_system{winTabEnabled, setWinTabEnabled} {
    m_tool = {{Device::Mouse, s.settings->mouseTool()}, {Device::Pen, s.settings->tabletTool()}};
    m_filter.f = [this](QObject* o, QEvent* e) { return appEvent(o, e); };
    m_native.onSideButton = [this](bool down) {
        m_nativeSide = down;
        penSeen();
        setSideButtons();
    };
    // On the application and not on the window: popups filter the window's events too, and would come first.
    qApp->installEventFilter(&m_filter);
    connect(s.settings, &ISettings::changed, this, [this](const QString& key) {
        if (key == u"tabletInput") applyTabletInput();
        else if (key == u"mouseTool") setTool(Device::Mouse, m_services.settings->mouseTool(), {});
        else if (key == u"tabletTool") setTool(Device::Pen, m_services.settings->tabletTool(), {});
        else if (key == u"penButton1" || key == u"penButton2") refreshHover();
    });
    if (s.settings->tabletInput() == TabletInput::WinTab) applyTabletInput();
}

PointerRouter::~PointerRouter() { attach(nullptr, nullptr); }

void PointerRouter::attach(QQuickWindow* w, ToolContext* c) {
    if (m_window && m_context) {
        finishAll();
        clearHover();
        showCursor({});
    }
    if (m_window) {
        m_window->disconnect(this);
    }
    disconnect(m_selectionChanged);
    m_tools.clear();
    m_mouse = m_pen = m_touch = {};
    m_ignoredPens.clear();
    m_space = m_middleSide = false;
    m_fingers.clear();
    m_navigating = false;
    m_window = w;
    m_context = w ? c : nullptr;
    if (!m_context) return;
    connect(w, &QObject::destroyed, this, [this] {
        m_context = nullptr;
        m_hoverTool.reset();
        m_mouse = m_pen = m_touch = {};
        m_tools.clear();
    });
    PenNative::disablePressAndHold(w);
    m_tool = {{Device::Mouse, c->settings.mouseTool()}, {Device::Pen, c->settings.tabletTool()}};
    m_options.clear();
    m_lassoed = false;
    m_selectionChanged = connect(&c->selection, &Selection::changed, this, [this] { if (m_context && m_context->selection.isEmpty()) m_lassoed = false; });
    emit toolChanged();
}

// ---- tools of the devices

ToolId PointerRouter::tool(Device d) const {
    if (d == Device::Eraser) return ToolId::Erase;
    if (d == Device::Touch) d = Device::Mouse;   // a finger without a pen works like the mouse
    return m_tool.at(d);
}

QVariantMap PointerRouter::toolOptions(Device d) const {
    const auto it = m_options.find(d == Device::Touch ? Device::Mouse : d);
    return it == m_options.end() ? QVariantMap() : it->second;
}

void PointerRouter::setTool(Device d, ToolId t, QVariantMap options) {
    if (d == Device::Touch) d = Device::Mouse;
    if (d == Device::Eraser && t != ToolId::Erase) return;
    if (tool(d) == t && toolOptions(d) == options) return;
    if (d != Device::Eraser) m_tool[d] = t;
    m_options[d] = options;
    refreshHover();
    emit toolChanged();
}

// Which tool a press would use now. Highest priority first: Space, eraser end, pen button, the device's tool.
PointerRouter::Mode PointerRouter::mode(Device d, QPointF screen) const {
    if (m_space) return {ToolId::Pan, false};
    if (d == Device::Eraser) return {ToolId::Erase};
    if (d == Device::Pen && (m_side1 || m_side2)) {
        switch (m_side1 ? m_services.settings->penButton1() : m_services.settings->penButton2()) {
        case PenAction::Select: return {ToolId::Select, false, false, true};
        case PenAction::Erase: return {ToolId::Erase, false};
        case PenAction::Pan: return {ToolId::Pan, false};
        case PenAction::Undo: return {tool(d), true, true};
        case PenAction::None: break;
        }
    }
    // What was just selected with the pen's button can be moved and resized without holding it.
    if (d == Device::Pen && m_lassoed && tool(d) != ToolId::Select && m_services.edit && m_services.edit->holds(screen)) return {ToolId::Select, false, false, true};
    return {tool(d)};
}

QVariantMap PointerRouter::optionsOf(Device d, const Mode& m) const {
    if (m.lasso) return {{QStringLiteral("lasso"), true}};
    return m.own ? toolOptions(d) : QVariantMap();
}

std::shared_ptr<ITool> PointerRouter::get(Device d, ToolId id) {
    auto& t = m_tools[{d, id}];
    if (!t) t = m_services.newTool(id);
    return t;
}

// ---- gestures

PointerEvent PointerRouter::point(Device d, Phase phase, QPointF scene, Qt::KeyboardModifiers modifiers, quint64 timeMs) const {
    PointerEvent p;
    p.device = d;
    p.phase = phase;
    p.screen = m_context->canvas.item()->mapFromScene(scene);
    p.board = m_context->canvas.toBoard(p.screen);
    p.modifiers = modifiers;
    p.timeUs = qint64(timeMs) * 1000;
    if (phase == Phase::Press || phase == Phase::Move) p.buttons = Qt::LeftButton;
    return p;
}

bool PointerRouter::toolActive() const {
    return m_mouse.state == State::Tool || m_pen.state == State::Tool || m_touch.state == State::Tool;
}
bool PointerRouter::usedByContact(const std::shared_ptr<ITool>& t) const {
    for (const Contact* c : {&m_mouse, &m_pen, &m_touch}) if (c->state == State::Tool && c->tool == t) return true;
    return false;
}

void PointerRouter::start(Contact& c, Device d, ToolId id, const QVariantMap& options, PointerEvent e) {
    const auto t = get(d, id);
    if (!t) {
        c.state = State::Ignored;
        if (c.source) m_ignoredPens.insert(c.source);
        return;
    }
    if (m_hoverTool != t) clearHover();
    m_hoverTool = t;
    m_hoverEvent = e;
    m_lastCanvas = d == Device::Mouse ? Device::Mouse : Device::Pen;
    if (d == Device::Pen && m_lassoed && id != ToolId::Select && id != ToolId::Pan) m_context->selection.clear();   // going on writing
    c.state = State::Tool;
    c.tool = t;
    c.id = id;
    c.options = options;
    e.phase = Phase::Press;
    send(c, e);
    showCursor(t->cursor());
}

void PointerRouter::send(Contact& c, PointerEvent e) {
    c.last = e;
    if (m_context) {
        if (auto* live = dynamic_cast<ILiveSession*>(&m_context->session)) {
            live->sendCursor(e.board, c.id);
        }
    }
    const auto keep = c.tool;            // the tool may close the board
    m_context->options = c.options;
    keep->event(e, *m_context);
}

void PointerRouter::end(Contact& c, PointerEvent e) {
    e.phase = Phase::Release;
    e.buttons = {};
    const auto t = c.tool;
    send(c, e);
    if (!m_context) return;
    c.state = State::None;
    c.tool.reset();
    if (e.device == Device::Pen && c.id == ToolId::Select) m_lassoed = tool(Device::Pen) != ToolId::Select && !m_context->selection.isEmpty();
    if (m_hoverTool != t && !usedByContact(t)) t->cancel(*m_context);  // another pointer has taken over
    if (m_hoverTool && m_hoverEvent && !toolActive()) {
        m_hoverEvent = e;
        m_hoverEvent->phase = Phase::Hover;
        if (const auto next = get(e.device, mode(e.device, e.screen).tool)) showCursor(next->cursor());
    }
}

void PointerRouter::cancel(Contact& c) {
    if (c.state != State::Tool) return;
    const auto t = c.tool;
    c.state = State::Ignored;
    c.tool.reset();
    if (c.source) m_ignoredPens.insert(c.source);
    m_context->options = c.options;
    t->cancel(*m_context);
}

void PointerRouter::finish(Contact& c) {
    if (c.state != State::Tool) return;
    const bool keeps = c.id == ToolId::Draw || c.id == ToolId::Erase || c.id == ToolId::Pan;
    if (!keeps) { cancel(c); return; }
    const auto source = c.source;
    end(c, c.last);
    c.state = State::Ignored;            // until the button is up
    if (source) m_ignoredPens.insert(source);
}

void PointerRouter::finishAll() {
    for (Contact* c : {&m_mouse, &m_pen, &m_touch}) if (m_context) finish(*c);
}

bool PointerRouter::cancelGesture() {
    if (!m_context || !toolActive()) return false;
    for (Contact* c : {&m_mouse, &m_pen, &m_touch}) cancel(*c);
    return true;
}

// ---- between gestures

void PointerRouter::hover(const PointerEvent& e) {
    if (toolActive()) return;
    const Mode m = mode(e.device, e.screen);
    if (m_context) {
        if (auto* live = dynamic_cast<ILiveSession*>(&m_context->session)) {
            live->sendCursor(e.board, m.tool);
        }
    }
    const auto t = get(e.device, m.tool);
    if (m_hoverTool != t) clearHover();
    m_hoverTool = t;
    m_hoverEvent = e;
    m_hoverEvent->phase = Phase::Hover;
    if (!t) return;
    m_context->options = optionsOf(e.device, m);
    t->event(*m_hoverEvent, *m_context);
    showCursor(t->cursor());
}

// The mode changed without a movement.
void PointerRouter::refreshHover() {
    if (!m_context || !m_hoverEvent || toolActive()) return;
    PointerEvent e = *m_hoverEvent;
    e.board = m_context->canvas.toBoard(e.screen);
    hover(e);
}

void PointerRouter::clearHover() {
    const auto t = std::exchange(m_hoverTool, nullptr);
    m_hoverEvent.reset();
    if (!t || !m_context || usedByContact(t)) return;
    t->cancel(*m_context);
}

void PointerRouter::showCursor(std::optional<QCursor> c) {
    if (c == m_cursor || !m_context) return;
    m_cursor = c;
    if (c) m_context->canvas.item()->setCursor(*c);
    else m_context->canvas.item()->unsetCursor();
}

// ---- events

bool PointerRouter::appEvent(QObject* o, QEvent* ev) {
    if (m_context && o == m_window) return windowEvent(ev);
    switch (ev->type()) {
    case QEvent::TabletEnterProximity:
        penSeen();
        m_penNear = true;
        break;
    case QEvent::TabletLeaveProximity: penLeft(); break;
    case QEvent::TabletPress:
    case QEvent::TabletMove:
    case QEvent::TabletRelease:
        // Other windows, and screens without a board: only for the button test in the settings.
        if (!o->isWindowType()) break;
        penSeen();
        m_penOverUi = true;
        m_penButtons = static_cast<QTabletEvent*>(ev)->buttons();
        setSideButtons();
        break;
    default: break;
    }
    return false;
}

bool PointerRouter::windowEvent(QEvent* ev) {
    if (!m_context || !m_window) return false;
    switch (ev->type()) {
    case QEvent::TabletPress:
    case QEvent::TabletMove:
    case QEvent::TabletRelease: return onTablet(static_cast<QTabletEvent*>(ev));
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:
    case QEvent::MouseMove:
    case QEvent::MouseButtonRelease: return onMouse(static_cast<QMouseEvent*>(ev));
    case QEvent::TouchBegin:
    case QEvent::TouchUpdate:
    case QEvent::TouchEnd:
    case QEvent::TouchCancel: return onTouch(static_cast<QTouchEvent*>(ev));
    case QEvent::Wheel: return onWheel(static_cast<QWheelEvent*>(ev));
    case QEvent::KeyPress:
    case QEvent::KeyRelease: return onKey(static_cast<QKeyEvent*>(ev));
    case QEvent::Leave:
        if (m_hoverEvent && m_hoverEvent->device == Device::Mouse && !toolActive()) clearHover();
        return false;
    case QEvent::FocusOut:
    case QEvent::Hide:
        m_space = false;
        finishAll();
        refreshHover();
        return false;
    case QEvent::PlatformSurface:
        if (static_cast<QPlatformSurfaceEvent*>(ev)->surfaceEventType() == QPlatformSurfaceEvent::SurfaceCreated)
            PenNative::disablePressAndHold(m_window);
        return false;
    default: return false;
    }
}

// ---- pen

void PointerRouter::penSeen() {
    if (m_tabletSeen) return;
    m_tabletSeen = true;
    emit tabletSeenChanged();
}

void PointerRouter::penLeft() {
    m_penNear = false;
    if (m_context) {
        finish(m_pen);
        if (m_hoverEvent && (m_hoverEvent->device == Device::Pen || m_hoverEvent->device == Device::Eraser) && !toolActive()) clearHover();
    }
    m_pen = {};
    m_ignoredPens.clear();
    m_penButtons = {};
    m_nativeSide = m_middleSide = false;
    m_penOverUi = true;
    setSideButtons();
}

// Under Windows Ink the first button comes from the pen's events or, while it hovers, from Windows directly.
// The second may arrive as a middle click. WinTab reports both with the pen's events.
void PointerRouter::setSideButtons() {
    // Qt adds the buttons of a mouse that is held at the same time.
    Qt::MouseButtons buttons = m_penButtons;
    if (m_mouse.state == State::Tool || m_mouse.state == State::Ui) buttons.setFlag(m_mouse.button, false);
    const bool one = m_nativeSide || (buttons & Qt::RightButton), two = m_middleSide || (buttons & Qt::MiddleButton);
    const bool new1 = one && !m_side1, new2 = two && !m_side2, any = one != m_side1 || two != m_side2;
    m_side1 = one;
    m_side2 = two;
    if (new1) sideButtonPressed(1);
    if (new2) sideButtonPressed(2);
    if (any && m_hoverEvent && m_hoverEvent->device == Device::Pen) refreshHover();
}

void PointerRouter::sideButtonPressed(int button) {
    emit penButtonSeen(button);
    const PenAction a = button == 1 ? m_services.settings->penButton1() : m_services.settings->penButton2();
    if (a != PenAction::Undo || !m_context || m_penOverUi || toolActive() || m_context->session.readOnly()) return;
    m_context->session.document().undo();
}

bool PointerRouter::onTablet(QTabletEvent* e) {
    const QPointF scene = e->position();
    const QPointingDevice* source = e->pointingDevice();
    const bool eraser = e->pointerType() == QPointingDevice::PointerType::Eraser;
    const bool measured = source && source->hasCapability(QInputDevice::Capability::Pressure);
    const Device device = eraser ? Device::Eraser : Device::Pen;
    const auto tips = e->buttons() & (Qt::LeftButton | Qt::RightButton);
    m_lastTablet.start();
    m_penPos = scene;
    m_penNear = true;
    penSeen();
    if (m_touch.state == State::Tool || m_navigating) {   // the hand arrives with the pen
        cancel(m_touch);
        m_navigating = false;
        m_touch.state = State::Ignored;
    }

    // The buttons may include those of the mouse, and events without a measurement (leaving) claim a pressure
    // of 0.5. So touching needs both.
    bool down = (tips || (e->buttons() & Qt::MiddleButton)) && (!measured || e->pressure() > 0);
    if (down) m_zeroPressure = 0;
    else if (m_pen.state == State::Tool && measured && tips && e->type() != QEvent::TabletRelease) down = ++m_zeroPressure < ZeroPressureEnds;

    const auto toUi = [&] { e->ignore(); return true; };        // Qt makes mouse events of it
    const auto taken = [&] { e->accept(); return true; };

    if (m_pen.state == State::Tool && source == m_pen.source) {
        m_penButtons = e->buttons();
        setSideButtons();
        PointerEvent p = point(device, down ? Phase::Move : Phase::Release, scene, e->modifiers(), e->timestamp());
        p.device = m_pen.last.device;
        p.pressure = measured ? std::clamp(double(e->pressure()), 0.0, 1.0) : 0.5;
        p.hasPressure = measured;
        p.clicks = m_pen.last.clicks;
        const bool alsoUi = m_pen.alsoUi;
        if (down) {
            send(m_pen, p);
        } else {
            const bool tap = distance(scene, m_penPressPos) < DoubleTapPx && p.clicks == 1
                && e->timestamp() - m_penPressTime < quint64(QGuiApplication::styleHints()->mouseDoubleClickInterval());
            m_penTapTime = tap ? e->timestamp() : 0;
            m_penTapPos = scene;
            end(m_pen, p);
            m_pen.source = nullptr;
        }
        return alsoUi ? toUi() : taken();
    }
    if (m_ignoredPens.contains(source) || m_pen.state == State::Tool) {
        if (source == m_pen.source || m_pen.state != State::Tool) {
            m_penButtons = e->buttons();
            setSideButtons();
        }
        if (down) m_ignoredPens.insert(source);
        else {
            m_ignoredPens.remove(source);
            if (m_pen.state == State::Ignored) m_pen = {};
        }
        return taken();
    }
    if (m_pen.state == State::Ignored) m_pen = {};

    const bool wasUi = m_pen.state == State::Ui;
    m_penOverUi = wasUi || blocked(scene);
    m_penButtons = e->buttons();
    setSideButtons();
    if (!m_context) return taken();
    if (wasUi) {
        if (!down && !e->buttons()) m_pen = {};
        return toUi();
    }
    if (m_penOverUi) {
        if (!toolActive()) { clearHover(); showCursor({}); }
        if (down || e->type() == QEvent::TabletPress) {
            m_pen.state = State::Ui;
            m_lastPenUi = true;
            m_penUiVia = Via::None;
            m_lastUi = Device::Pen;
        }
        return toUi();
    }

    PointerEvent p = point(device, down ? Phase::Press : Phase::Hover, scene, e->modifiers(), e->timestamp());
    p.pressure = measured ? std::clamp(double(e->pressure()), 0.0, 1.0) : 0.5;
    p.hasPressure = measured;
    if (!down) {
        hover(p);
        // The interface has to notice that the pen has left its buttons. Clicks of side buttons are not passed on.
        return e->buttons() || e->type() != QEvent::TabletMove ? taken() : toUi();
    }

    const bool twice = m_penTapTime && e->timestamp() - m_penTapTime < quint64(QGuiApplication::styleHints()->mouseDoubleClickInterval())
        && distance(scene, m_penTapPos) < DoubleTapPx;
    p.clicks = twice ? 2 : 1;
    m_penTapTime = 0;
    m_penPressPos = scene;
    m_penPressTime = e->timestamp();
    m_zeroPressure = 0;
    m_lastPenUi = false;
    m_penUiVia = Via::None;
    const Mode m = mode(device, p.screen);
    if (m.nothing) {
        m_ignoredPens.insert(source);
        return taken();
    }
    m_pen.source = source;
    m_pen.alsoUi = popupOpen();
    start(m_pen, device, m.tool, optionsOf(device, m), p);
    return m_pen.alsoUi ? toUi() : taken();
}

// ---- mouse

bool PointerRouter::nearPen(QPointF scene) const {
    return m_penNear && distance(scene, m_penPos) < (m_pen.state == State::Tool ? SamePlaceDownPx : SamePlacePx);
}

// Mouse events that Windows or the tablet driver made from pen or touch input. Under Windows Ink they are marked.
// With WinTab the driver moves the real cursor, so only the position tells.
bool PointerRouter::isFromPen(const QMouseEvent* e) const {
    if (e->source() != Qt::MouseEventNotSynthesized) return true;
    return m_system.winTab() && nearPen(e->position()) && m_lastTablet.isValid() && m_lastTablet.elapsed() < PenRecentMs;
}

// Presses made from pen or touch. Returns whether they are kept away from the interface.
bool PointerRouter::onPenMouse(QMouseEvent* e) {
    const auto pass = [&](bool yes) { m_mouse.state = yes ? State::Ui : State::Ignored; return !yes; };
    const auto source = m_native.buttonSource();
    if (source == PenNative::Source::Touch || (source != PenNative::Source::Pen && m_lastTouch.isValid() && m_lastTouch.elapsed() < PenRecentMs))
        return pass(m_lastTouchUi);
    const bool tabletWorks = m_penNear || (m_lastTablet.isValid() && m_lastTablet.elapsed() < PenRecentMs);
    if (tabletWorks) {
        // The tablet events were already handled. Only a press on the interface may need this one.
        const bool needed = m_lastPenUi && m_penUiVia != Via::Qt;
        if (needed) m_penUiVia = Via::Windows;
        return pass(needed);
    }

    // The pen only arrives as a mouse. Use it that way, and try the other input system afterwards.
    penSeen();
    if (m_services.settings->tabletInput() == TabletInput::Automatic && !m_winTabTried && !m_system.winTab()) m_winTabPending = true;
    if (blocked(e->position())) {
        m_lastUi = Device::Pen;
        return pass(true);
    }
    const PointerEvent p = point(Device::Pen, Phase::Press, e->position(), e->modifiers(), e->timestamp());
    const Mode m = mode(Device::Pen, p.screen);
    start(m_mouse, Device::Pen, m.tool, optionsOf(Device::Pen, m), p);
    return true;
}

bool PointerRouter::onMouse(QMouseEvent* e) {
    const QPointF scene = e->position();
    if (isStylus(e->pointingDevice())) {
        // Made by Qt from a tablet event that was left to the interface. Never for a tool.
        if (e->type() == QEvent::MouseButtonPress) {
            if (m_penUiVia == Via::Windows) return true;
            m_penUiVia = Via::Qt;
        }
        return m_penUiVia == Via::Windows;
    }
    switch (e->type()) {
    case QEvent::MouseButtonDblClick:
        if (m_mouse.state == State::Tool) return !m_mouse.alsoUi;   // comes directly after the second press
        if (m_mouse.state == State::Ignored) return true;
        if (m_mouse.state == State::Ui) return false;
        [[fallthrough]];
    case QEvent::MouseButtonPress: {
        if (m_mouse.state == State::Tool) return true;
        if (m_mouse.state == State::Ui && (e->buttons() & ~Qt::MouseButtons(e->button()))) return false;
        m_mouse = {};
        m_mouse.button = e->button();
        if (e->button() == Qt::MiddleButton && nearPen(scene)) {
            m_middleSide = true;
            setSideButtons();
            m_mouse.state = State::Ignored;
            return true;
        }
        if (isFromPen(e)) return onPenMouse(e);
        if (blocked(scene)) {
            m_mouse.state = State::Ui;
            m_lastUi = Device::Mouse;
            return false;
        }
        const bool pans = e->button() == Qt::MiddleButton || e->button() == Qt::RightButton;
        if (e->button() != Qt::LeftButton && !pans) {
            m_mouse.state = State::Ui;
            return false;
        }
        PointerEvent p = point(Device::Mouse, Phase::Press, scene, e->modifiers(), e->timestamp());
        p.buttons = e->button();
        // Qt reports a double-click only after the second press, so real presses are counted here.
        const auto* hints = QGuiApplication::styleHints();
        const bool twice = e->button() == Qt::LeftButton && e->spontaneous() && m_mouseClickTime
            && e->timestamp() - m_mouseClickTime < quint64(hints->mouseDoubleClickInterval())
            && distance(scene, m_mouseClickPos) <= hints->mouseDoubleClickDistance();
        p.clicks = twice || e->type() == QEvent::MouseButtonDblClick ? 2 : 1;
        m_mouseClickTime = twice || e->button() != Qt::LeftButton ? 0 : e->timestamp();
        m_mouseClickPos = scene;
        const Mode m = pans ? Mode{ToolId::Pan, false} : mode(Device::Mouse, p.screen);
        m_mouse.alsoUi = popupOpen();
        start(m_mouse, Device::Mouse, m.tool, optionsOf(Device::Mouse, m), p);
        return !m_mouse.alsoUi;
    }
    case QEvent::MouseMove: {
        if (m_mouse.state == State::Tool) {
            PointerEvent p = point(m_mouse.last.device, Phase::Move, scene, e->modifiers(), e->timestamp());
            p.clicks = m_mouse.last.clicks;
            p.buttons = m_mouse.button;
            const bool alsoUi = m_mouse.alsoUi;
            if (e->buttons() & m_mouse.button) send(m_mouse, p);
            else end(m_mouse, m_mouse.last);                         // the release was lost
            return !alsoUi;
        }
        if (m_mouse.state != State::None && !e->buttons()) m_mouse = {};
        if (m_mouse.state == State::Ignored) return true;
        if (m_mouse.state == State::Ui || isFromPen(e) || nearPen(scene) || toolActive()) return false;
        if (blocked(scene)) {
            clearHover();
            showCursor({});
        } else hover(point(Device::Mouse, Phase::Hover, scene, e->modifiers(), e->timestamp()));
        return false;
    }
    default: break;
    }

    // Release
    if (e->button() == Qt::MiddleButton && m_middleSide) {
        m_middleSide = false;
        setSideButtons();
        if (m_mouse.state == State::Ignored) m_mouse = {};
        return true;
    }
    bool keep = false;
    if (m_mouse.state == State::Tool) {
        if (e->button() != m_mouse.button) return true;
        PointerEvent p = point(m_mouse.last.device, Phase::Release, scene, e->modifiers(), e->timestamp());
        p.clicks = m_mouse.last.clicks;
        keep = !m_mouse.alsoUi;
        end(m_mouse, p);
    } else if (m_mouse.state == State::Ignored) {
        if (e->button() == Qt::MiddleButton || !e->buttons()) m_mouse = {};
        keep = true;
    } else if (m_mouse.state == State::Ui && !e->buttons()) {
        m_mouse = {};
    }
    if (m_winTabPending) switchToWinTab();
    return keep;
}

// ---- Windows Ink and WinTab

void PointerRouter::setInputSystem(InputSystem s) {
    m_system = std::move(s);
    m_winTabTried = m_winTabPending = false;
}

void PointerRouter::applyTabletInput() {
    const TabletInput wanted = m_services.settings->tabletInput();
    m_winTabTried = m_winTabPending = false;
    if (m_system.setWinTab(wanted == TabletInput::WinTab) || wanted != TabletInput::WinTab) return;
    // Later, so that whoever installs the modules can connect first.
    QMetaObject::invokeMethod(this, [this] { emit message(tr("WinTab is not available. The tablet uses Windows Ink.")); }, Qt::QueuedConnection);
}

void PointerRouter::switchToWinTab() {
    m_winTabPending = false;
    m_winTabTried = true;
    emit message(m_system.setWinTab(true)
        ? tr("Windows Ink did not deliver the pen's input, so the app now uses WinTab. You can change this in the settings.")
        : tr("The pen works without pressure, because neither Windows Ink nor WinTab delivers its input. Check the tablet's driver."));
}

// ---- touch and wheel

bool PointerRouter::onTouch(QTouchEvent* e) {
    if (e->pointingDevice() && e->pointingDevice()->type() == QInputDevice::DeviceType::TouchPad) return false;
    m_lastTouch.start();
    QList<QPointF> fingers;
    for (const auto& p : e->points()) if (p.state() != QEventPoint::State::Released) fingers << p.position();
    const bool penInUse = m_penNear || m_pen.state == State::Tool || (m_lastTablet.isValid() && m_lastTablet.elapsed() < PenRecentMs);

    if (e->type() == QEvent::TouchBegin) {
        cancel(m_touch);
        m_touch = {};
        m_navigating = false;
        m_fingers.clear();
        const bool ui = std::any_of(fingers.begin(), fingers.end(), [&](QPointF p) { return blocked(p); });
        m_lastTouchUi = ui || (popupOpen() && !penInUse);
        if (ui) m_lastUi = m_lastCanvas;
        if (m_lastTouchUi) m_touch.state = State::Ui;
        else if (penInUse) m_touch.state = State::Ignored;
    }
    const bool over = e->type() == QEvent::TouchEnd || e->type() == QEvent::TouchCancel || fingers.isEmpty();
    if (m_touch.state == State::Ui) {
        if (over) m_touch = {};
        return false;
    }
    e->accept();
    if (over) {
        if (e->type() == QEvent::TouchCancel) cancel(m_touch);
        else if (m_touch.state == State::Tool) {
            const auto t = m_touch.tool;
            end(m_touch, m_touch.last);
            if (m_hoverTool == t) clearHover();
        }
        m_touch = {};
        m_navigating = false;
        m_fingers.clear();
        return true;
    }
    if (m_touch.state == State::Ignored) return true;

    if (fingers.size() == 1 && !m_navigating) {
        // A resting hand must not draw, so a single finger only works for people without a pen.
        if (m_tabletSeen) { m_fingers = fingers; return true; }
        PointerEvent p = point(Device::Touch, Phase::Move, fingers.first(), e->modifiers(), e->timestamp());
        if (m_touch.state == State::Tool) send(m_touch, p);
        else {
            const Mode m = mode(Device::Touch, p.screen);
            start(m_touch, Device::Touch, m.tool, optionsOf(Device::Touch, m), p);
        }
        return true;
    }

    // Two or more fingers move and zoom the view.
    if (m_touch.state == State::Tool) {
        cancel(m_touch);
        m_touch.state = State::None;
    }
    m_navigating = true;
    if (m_mouse.state == State::Tool) return true;
    if (fingers.size() >= 2 && m_fingers.size() == fingers.size()) {
        const auto middle = [](const QList<QPointF>& v) { QPointF s; for (const auto& p : v) s += p; return s / double(v.size()); };
        const auto spread = [](const QList<QPointF>& v, QPointF m) { double s = 0; for (const auto& p : v) s += distance(p, m); return s / double(v.size()); };
        QQuickItem* item = m_context->canvas.item();
        const QPointF was = middle(m_fingers), is = middle(fingers);
        const double before = spread(m_fingers, was), after = spread(fingers, is);
        const QPointF held = m_context->canvas.toBoard(item->mapFromScene(was));
        Viewport v = m_context->canvas.view();
        if (before > 1 && after > 1) v.zoom = std::clamp(v.zoom * after / before, MinZoom, MaxZoom);
        v.center = held - (item->mapFromScene(is) - QPointF(item->width(), item->height()) / 2) / v.zoom;
        m_context->canvas.setView(v, false);
    }
    m_fingers = fingers;
    return true;
}

bool PointerRouter::onWheel(QWheelEvent* e) {
    if (blocked(e->position())) return false;
    e->accept();
    if (toolActive()) return true;
    const QPoint a = e->angleDelta();
    const auto source = m_native.wheelSource();
    bool touchpad = source == PenNative::Source::Touchpad;
    if (source == PenNative::Source::Unknown) {
        // Touchpads send small steps, wheels whole notches.
        touchpad = !e->pixelDelta().isNull() || a.y() % int(Notch) != 0 || a.x() % int(Notch) != 0
            || (m_touchpadAge.isValid() && m_touchpadAge.elapsed() < TouchpadGestureMs);
        if (touchpad) m_touchpadAge.start();
    }
    ICanvas& canvas = m_context->canvas;
    const bool ctrl = e->modifiers() & Qt::ControlModifier, shift = e->modifiers() & Qt::ShiftModifier;
    if (ctrl || (!touchpad && !shift && a.x() == 0)) {
        // Windows reports pinching on a touchpad as Ctrl and wheel, in small steps.
        const double notches = a.y() / Notch;
        if (notches != 0) canvas.zoomAt(canvas.item()->mapFromScene(e->position()), touchpad ? std::exp(notches) : std::pow(WheelZoom, notches));
    } else {
        const QPointF d = shift && a.x() == 0 ? QPointF(a.y(), 0) : QPointF(a);
        Viewport v = canvas.view();
        v.center -= d / Notch * WheelPanPx / v.zoom;
        canvas.setView(v, false);
    }
    refreshHover();
    return true;
}

// ---- keyboard

bool PointerRouter::typing() const {
    if (m_services.textEditing && m_services.textEditing->active()) return true;
    const QQuickItem* focus = m_window->activeFocusItem();
    if (!focus) return false;
    if (focus->flags() & QQuickItem::ItemAcceptsInputMethod) return true;
    for (const QQuickItem* i = focus; i; i = i->parentItem()) if (isClass(i, "QQuickPopupItem")) return true;  // a dialog's buttons
    return false;
}

bool PointerRouter::onKey(QKeyEvent* e) {
    const bool press = e->type() == QEvent::KeyPress;
    if (e->key() == Qt::Key_Space) {
        if (press) {
            if (m_space) return true;
            if (e->isAutoRepeat() || (e->modifiers() & ~Qt::KeypadModifier) || typing()) return false;
            m_space = true;
        } else {
            if (!m_space) return false;
            if (e->isAutoRepeat()) return true;
            m_space = false;
        }
        refreshHover();
        return true;
    }
    if (e->key() == Qt::Key_Shift && !e->isAutoRepeat()) {
        // Shift has an effect at once, not only with the next movement.
        for (Contact* c : {&m_mouse, &m_pen, &m_touch}) {
            if (!m_context || c->state != State::Tool) continue;
            PointerEvent p = c->last;
            p.phase = Phase::Move;
            p.modifiers.setFlag(Qt::ShiftModifier, press);
            send(*c, p);
        }
    }
    return false;
}

// ---- the interface above the canvas

static bool covered(const QQuickItem* item, QPointF scene) {
    for (const QQuickItem* c : item->childItems()) {
        if (!c->isVisible()) continue;
        const bool inside = c->contains(c->mapFromScene(scene));
        if (c->clip() && !inside) continue;
        if (inside && c->property("blocksCanvas").toBool()) return true;
        if (covered(c, scene)) return true;
    }
    return false;
}

static const QQuickItem* overlayOf(const QQuickWindow* w) {
    for (const QQuickItem* c : w->contentItem()->childItems()) if (c->isVisible() && isClass(c, "QQuickOverlay")) return c;
    return nullptr;
}

bool PointerRouter::blocked(QPointF scene) const {
    // Popups, and the shade behind modal ones, count as interface without being marked.
    if (const QQuickItem* overlay = overlayOf(m_window))
        for (const QQuickItem* c : overlay->childItems())
            if (c->isVisible() && !isToolTip(c) && c->contains(c->mapFromScene(scene))) return true;
    return covered(m_window->contentItem(), scene);
}

bool PointerRouter::popupOpen() const {
    if (const QQuickItem* overlay = overlayOf(m_window))
        for (const QQuickItem* c : overlay->childItems())
            if (c->isVisible() && isClass(c, "QQuickPopupItem") && !isToolTip(c)) return true;
    return false;
}

void installInput(Services& s) {
    s.router = s.make<PointerRouter>(s);
    s.tools.insert(ToolId::Draw, [&s] { return std::make_unique<DrawTool>(s); });
    s.tools.insert(ToolId::Pan, [] { return std::make_unique<PanTool>(); });
}

}  // namespace wb
