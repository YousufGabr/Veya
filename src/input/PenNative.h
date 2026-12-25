// What Windows knows and Qt does not pass on: which device a mouse message comes from, and the side button
// of a pen that is not touching.
#pragma once
#include <QAbstractNativeEventFilter>
#include <QElapsedTimer>
#include <functional>

class QWindow;

namespace wb {

class PenNative final : public QAbstractNativeEventFilter {
public:
    enum class Source { Unknown, Mouse, Touchpad, Touch, Pen };
    PenNative();
    ~PenNative() override;
    // The device behind the wheel or button message that arrived last; Unknown if that was a while ago.
    Source wheelSource() const { return recent(m_wheelAge) ? m_wheel : Source::Unknown; }
    Source buttonSource() const { return recent(m_buttonAge) ? m_button : Source::Unknown; }
    std::function<void(bool)> onSideButton;

    // Holding the pen still must not become a right click, and no circles appear around the pen.
    static void disablePressAndHold(QWindow*);
    bool nativeEventFilter(const QByteArray&, void* message, qintptr*) override;
private:
    static bool recent(const QElapsedTimer& t) { return t.isValid() && t.elapsed() < 100; }
    Source m_wheel = Source::Unknown, m_button = Source::Unknown;
    QElapsedTimer m_wheelAge, m_buttonAge;
    bool m_side = false;
};

}  // namespace wb
