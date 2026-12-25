// A test board with the text overlay on the canvas, and keyboard focus without using the real screen.
#pragma once
#include "TestBoard.h"
#include "TextEditing.h"
#include <QQuickTextDocument>
#include <QTextBlock>
#include <QTextLayout>
#include <qpa/qwindowsysteminterface.h>

struct EditorBoard : wbtest::TestBoard {
    wb::TextEditing* editing;
    QQuickItem *overlay = nullptr, *edit = nullptr;
    explicit EditorBoard(const wb::BoardSnapshot& s = {}) : TestBoard(s) {
        editing = static_cast<wb::TextEditing*>(services.textEditing);
        addOverlay();
        QWindowSystemInterface::handleFocusWindowChanged(&view);
        QCoreApplication::processEvents();
    }
    void addOverlay() {
        QQmlComponent c(view.engine(), QUrl(QStringLiteral("qrc:/wb/text/TextEditorOverlay.qml")));
        if (!c.isReady()) qFatal("%s", qPrintable(c.errorString()));
        overlay = qobject_cast<QQuickItem*>(c.create());
        overlay->setParent(view.rootObject());
        overlay->setParentItem(view.rootObject());
        overlay->setSize(view.rootObject()->size());
        edit = overlay->findChild<QQuickItem*>(QStringLiteral("textEdit"));
    }
    wb::Document& d() { return doc(); }
    void type(const QString& s) {
        for (const QChar c : s) {
            const int key = c == u'\n' ? int(Qt::Key_Return) : c.toUpper().unicode();
            const QString text = c == u'\n' ? QStringLiteral("\r") : QString(c);
            press(key, {}, text);
        }
    }
    void press(int key, Qt::KeyboardModifiers m = {}, const QString& text = {}) {
        for (auto t : {QEvent::KeyPress, QEvent::KeyRelease}) {
            if (t == QEvent::KeyPress) { QKeyEvent o(QEvent::ShortcutOverride, key, m, text); o.ignore(); QCoreApplication::sendEvent(&view, &o); overridden = o.isAccepted(); }
            QKeyEvent e(t, key, m, text);
            QCoreApplication::sendEvent(&view, &e);
        }
    }
    bool overridden = false;
    void click(QPointF board) { mouse(QEvent::MouseButtonPress, board); mouse(QEvent::MouseButtonRelease, board); QCoreApplication::processEvents(); }
    void select(int from, int to) { QMetaObject::invokeMethod(edit, "select", Q_ARG(int, from), Q_ARG(int, to)); }
    QTextDocument* textDocument() { return edit->property("textDocument").value<QQuickTextDocument*>()->textDocument(); }
    wb::ObjectPtr only() { return d().count() == 1 ? d().inOrder().first() : nullptr; }
    QString text(const wb::ObjectPtr& o) { return o ? wb::plainText(*wb::runsOf(*o)) : QStringLiteral("(none)"); }
    static QList<int> lines(const QTextDocument& d) {
        QList<int> v;
        d.size();                                          // documents are laid out when first asked
        for (auto b = d.begin(); b.isValid(); b = b.next()) for (int i = 0; i < b.layout()->lineCount(); ++i) v << b.position() + b.layout()->lineAt(i).textStart();
        return v;
    }
};
