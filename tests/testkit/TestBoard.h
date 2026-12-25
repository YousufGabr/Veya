// A window with the canvas and an open board, connected to every module. For tests that need a scene.
// See showTestWindow for where the window is.
#pragma once
#include "BoardFactory.h"
#include "TabletSim.h"
#include "TestMain.h"
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryFile>

namespace wbtest {
struct TestBoard {
    Modules modules;
    wb::Services& services = modules.services;
    QQuickView view;
    wb::ICanvas* canvas = nullptr;
    wb::Selection selection;
    std::shared_ptr<wb::IBoardSession> session;
    std::unique_ptr<wb::ToolContext> context;
    qint64 mouseTime = 1000;

    explicit TestBoard(const wb::BoardSnapshot& s = {}, const wb::AssetMap& a = {}, QSize size = {800, 600}, bool inCorner = true) {
        QQmlComponent c(view.engine());
        c.setData("import QtQuick\nimport Whiteboard.Canvas\n"
                  "Item { WhiteboardCanvas { objectName: 'canvas'; anchors.fill: parent }\n"
                  " Rectangle { objectName: 'panel'; property bool blocksCanvas: true; property int clicks: 0;"
                  " anchors.right: parent.right; width: 60; height: 60; visible: false; color: 'gray';"
                  " TapHandler { onTapped: parent.clicks++ } } }", QUrl(QStringLiteral("qrc:/TestBoard.qml")));
        if (!c.isReady()) qFatal("%s", qPrintable(c.errorString()));
        auto* root = qobject_cast<QQuickItem*>(c.create());
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.setContent(QUrl(), nullptr, root);
        view.resize(size);
        if (inCorner) { if (!showTestWindow(view)) qFatal("window not exposed"); }
        else { view.show(); if (!QTest::qWaitForWindowExposed(&view)) qFatal("window not exposed"); }
        canvas = dynamic_cast<wb::ICanvas*>(root->findChild<QQuickItem*>(QStringLiteral("canvas")));
        if (!canvas) qFatal("no canvas");
        session = modules.board(s, a);
        if (!session) qFatal("no session");
        context.reset(new wb::ToolContext{*session, *canvas, selection, *services.settings, services, session->pens().first(), {}});
        canvas->setSession(session.get());
        canvas->setView({{0, 0}, 1}, false);
        services.edit->setContext(context.get());
        services.textEditing->setContext(context.get());
        services.import->setContext(context.get());
        services.router->attach(&view, context.get());
    }
    ~TestBoard() {
        services.textEditing->setContext(nullptr);
        services.router->attach(nullptr, nullptr);
        services.import->setContext(nullptr);
        services.edit->setContext(nullptr);
        selection.clear();
        canvas->setSession(nullptr);
        services.content->release(session->assets());
        context.reset();
        session->flush(10000);
        session.reset();
    }
    wb::Document& doc() { return session->document(); }
    QQuickItem* panel() { return view.rootObject()->findChild<QQuickItem*>(QStringLiteral("panel")); }
    QPointF at(QPointF board) { return canvas->item()->mapToScene(canvas->toScreen(board)); }  // window position
    void mouse(QEvent::Type t, QPointF board, Qt::MouseButton b = Qt::LeftButton, Qt::KeyboardModifiers m = {}) {
        mouseWindow(t, at(board), b, m);
    }
    void mouseWindow(QEvent::Type t, QPointF p, Qt::MouseButton b = Qt::LeftButton, Qt::KeyboardModifiers m = {}) {
        const bool held = t != QEvent::MouseButtonRelease && b != Qt::NoButton;
        QMouseEvent e(t, p, p, view.mapToGlobal(p), t == QEvent::MouseMove ? Qt::NoButton : b, held ? Qt::MouseButtons(b) : Qt::NoButton, m);
        e.setTimestamp(quint64(mouseTime += 5));
        QCoreApplication::sendEvent(&view, &e);
    }
    void drag(const QList<QPointF>& board, Qt::MouseButton b = Qt::LeftButton, Qt::KeyboardModifiers m = {}) {
        mouse(QEvent::MouseButtonPress, board.first(), b, m);
        for (const auto& p : board) mouse(QEvent::MouseMove, p, b, m);
        mouse(QEvent::MouseButtonRelease, board.last(), b, m);
    }
    // Runs a tool without the router.
    void use(wb::ITool& t, const QList<QPointF>& board, QVariantMap options = {}, Qt::KeyboardModifiers m = {}) {
        context->options = options;
        const auto send = [&](wb::Phase ph, QPointF p) {
            t.event({wb::Device::Mouse, ph, canvas->toScreen(p), p, 0.5, false, ph == wb::Phase::Release ? Qt::NoButton : Qt::LeftButton, m, 1, mouseTime += 5000}, *context);
        };
        send(wb::Phase::Press, board.first());
        for (const auto& p : board) send(wb::Phase::Move, p);
        send(wb::Phase::Release, board.last());
    }
    QImage grab() { QCoreApplication::processEvents(); return view.grabWindow(); }
    // Grabs until the picture stops changing, for modules that load in the background.
    QImage settled(int timeoutMs = 5000) {
        QImage last = grab();
        for (int same = 0, t = 0; same < 3 && t < timeoutMs; t += 60) {
            QTest::qWait(60);
            const QImage now = grab();
            same = now == last ? same + 1 : 0;
            last = now;
        }
        return last;
    }
    QColor pixel(const QImage& i, QPointF board) {
        const QPointF p = at(board) * i.devicePixelRatio();
        return i.pixelColor(p.toPoint());
    }
};
}  // namespace wbtest
