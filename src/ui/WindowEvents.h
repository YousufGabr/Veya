// Watches the window's input: which device was used last, presses that close popups, and shortcuts.
// Never takes pointer events away; those belong to the router.
#pragma once
#include "Tools.h"
#include <QKeyEvent>
#include <QPointer>
#include <QQuickWindow>
#include <functional>
#include <optional>

namespace wb {
class WindowEvents final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool canvasPressed READ canvasPressed NOTIFY canvasPressedChanged)
    Q_PROPERTY(bool dialogOpen READ dialogOpen NOTIFY dialogOpenChanged)
public:
    using QObject::QObject;
    void attach(QQuickWindow*);              // call again after others added filters: the newest is asked first
    QQuickWindow* window() const { return m_window; }
    bool canvasPressed() const { return m_canvasPressed; }
    bool dialogOpen() const { return m_dialogs > 0; }
    bool popupOpen() const { return m_popups > 0; }
    Device lastDevice() const { return m_last; }
    std::optional<QPointF> canvasPointer() const;  // scene position of mouse or pen, if it is over the canvas
    bool typing() const;                     // the keyboard focus is in a text field
    bool focusInPopup() const;
    Q_INVOKABLE void opened(bool dialog);
    Q_INVOKABLE void closed(bool dialog);
    std::function<bool(QKeyEvent&)> keys;    // true: used
signals:
    void canvasPressedChanged();
    void dialogOpenChanged();
    void pressed(QPointF scene);
    void closePopups();
    void penButton(int button);              // 1 or 2
private:
    bool eventFilter(QObject*, QEvent*) override;
    void press(QPointF scene);
    void setCanvasPressed(bool);
    QPointer<QQuickWindow> m_window;
    Device m_last = Device::Mouse;
    std::optional<QPointF> m_pointer;
    int m_popups = 0, m_dialogs = 0;
    bool m_canvasPressed = false;
};
}  // namespace wb
