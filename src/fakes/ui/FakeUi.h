#pragma once
#include "Services.h"
#include <QQuickItem>

namespace wb {
class FakeBoard final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
public:
    explicit FakeBoard(Services& s) : m_services(s) {}
    ~FakeBoard() override { close(); }
    bool canUndo() const { return m_session && m_session->document().canUndo(); }
    Q_INVOKABLE void open(QQuickItem* canvas);
    Q_INVOKABLE void close();
    Q_INVOKABLE void undo() { if (m_session) m_session->document().undo(); }
signals:
    void changed();
private:
    Services& m_services;
    std::shared_ptr<IBoardSession> m_session;
    ICanvas* m_canvas = nullptr;
    Selection m_selection;
    std::unique_ptr<ToolContext> m_context;
};
}  // namespace wb
