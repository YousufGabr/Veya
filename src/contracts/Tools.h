// Pointer input and tools. The router is module "input" (P05); see CONTRACTS.md for who provides which tool.
#pragma once
#include "Canvas.h"
#include "Document.h"
#include "Storage.h"
#include <QCursor>
#include <QVariantMap>

class QQuickWindow;

namespace wb {
struct Services;

enum class Device : quint8 { Mouse, Pen, Eraser, Touch };
enum class Phase : quint8 { Hover, Press, Move, Release, Cancel };

struct PointerEvent {
    Device device = Device::Mouse;
    Phase phase = Phase::Hover;
    QPointF screen, board;
    double pressure = 0.5;
    bool hasPressure = false;
    Qt::MouseButtons buttons;
    Qt::KeyboardModifiers modifiers;
    int clicks = 1;            // 2 for the second press of a double-click
    qint64 timeUs = 0;
};

// Everything a tool may use for the open board. Made by module "ui" and valid while the board is open.
struct ToolContext {
    IBoardSession& session;
    ICanvas& canvas;
    Selection& selection;
    ISettings& settings;
    Services& services;
    PenProfile pen;            // the selected pen, kept current by "ui"
    QVariantMap options;       // of the active tool, set by the router before each event
};

class ITool {
public:
    virtual ~ITool() = default;
    virtual void event(const PointerEvent&, ToolContext&) = 0;
    virtual void cancel(ToolContext&) = 0;      // undo what the current gesture shows
    virtual QCursor cursor() const = 0;
};

// Tool options: Shape {"shape": "line|rectangle|ellipse|triangle|diamond", "style": int LineStyle},
// Arrow {"double": bool, "style": int LineStyle}, Select {"lasso": bool} (free form instead of a rectangle; set by the pen's button),
// Note {"fill": uint color}, Emoji {"code": string}, Erase {"mode": int EraseMode} (missing: setting).
class IPointerRouter : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual void attach(QQuickWindow*, ToolContext*) = 0;  // nullptr, nullptr detaches
    virtual ToolId tool(Device) const = 0;
    virtual void setTool(Device, ToolId, QVariantMap options = {}) = 0;
    virtual QVariantMap toolOptions(Device) const = 0;
    virtual Device lastUiDevice() const = 0;     // which device pressed the last button: Mouse or Pen
    virtual bool tabletSeen() const = 0;
    virtual bool cancelGesture() = 0;            // for Esc; true if a gesture was in progress
signals:
    void toolChanged();
    void tabletSeenChanged();
    void penButtonSeen(int button);              // 1 or 2
    void message(QString text);
};

}  // namespace wb
