// Stand-in: one board that opens at once, drawn on with the mouse, and an undo button.
#include "FakeUi.h"
#include <QQmlEngine>
#include <QQuickWindow>

namespace wb {
void FakeBoard::open(QQuickItem* item) {
    close();
    m_canvas = dynamic_cast<ICanvas*>(item);
    if (!m_canvas) { qWarning("WhiteboardCanvas is not an ICanvas"); return; }
    const auto id = m_services.library->create(QStringLiteral("Test board"), m_services.settings->backgroundPresets().first().style,
                                               m_services.settings->penPresets().first().pens);
    const OpenResult r = m_services.library->open(id.value.value_or(QUuid()));
    if (!r.session) { qWarning() << r.error; return; }
    m_session = r.session;
    connect(&m_session->document(), &Document::historyChanged, this, &FakeBoard::changed);
    m_context.reset(new ToolContext{*m_session, *m_canvas, m_selection, *m_services.settings, m_services, m_session->pens().first(), {}});
    m_canvas->setSession(m_session.get());
    m_services.edit->setContext(m_context.get());
    m_services.textEditing->setContext(m_context.get());
    m_services.import->setContext(m_context.get());
    m_services.router->attach(item->window(), m_context.get());
    m_services.router->setTool(Device::Mouse, ToolId::Draw);
    emit changed();
}
void FakeBoard::close() {
    if (!m_session) return;
    m_services.textEditing->setContext(nullptr);
    m_services.router->attach(nullptr, nullptr);
    m_services.import->setContext(nullptr);
    m_services.edit->setContext(nullptr);
    m_selection.clear();
    m_canvas->setSession(nullptr);
    m_services.content->release(m_session->assets());
    m_context.reset();
    m_session->flush(5000);
    m_session.reset();
}
void installUi(Services& s) {
    qmlRegisterSingletonInstance("Whiteboard.Fake", 1, 0, "Board", s.make<FakeBoard>(s));
}
}  // namespace wb
