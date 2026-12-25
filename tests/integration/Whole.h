// The complete app in one process, as main.cpp starts it: real modules, real interface, real files in a temporary folder.
#pragma once
#include "AppController.h"
#include "BoardController.h"
#include "BoardFactory.h"
#include "TabletSim.h"
#include "TestMain.h"
#include <QCryptographicHash>
#include <QQmlApplicationEngine>
#include <QQuickWindow>

namespace wbtest {
using Contents = QMap<QUuid, QByteArray>;
// Objects without the fields that change with every step.
inline Contents contents(const wb::Document& d, bool withTimes = false) {
    Contents out;
    for (const auto& p : d.inOrder()) {
        wb::Object o = *p;
        if (!withTimes) { o.created = o.modified = 0; o.revision = 0; }
        out.insert(o.id, wb::encodeObject(o));
    }
    return out;
}
inline QByteArray digest(const wb::Document& d) {
    QCryptographicHash h(QCryptographicHash::Sha1);
    for (const auto& o : contents(d)) h.addData(o);
    return h.result().toHex();
}

// Warnings of QML files, which otherwise nobody would notice: a wrong address, a method of null.
inline QStringList& qmlProblems() { static QStringList l; return l; }
inline void watchQml() {
    static QtMessageHandler before = nullptr;
    if (before) return;
    before = qInstallMessageHandler([](QtMsgType t, const QMessageLogContext& c, const QString& m) {
        if (t != QtInfoMsg && t != QtDebugMsg && m.contains(QLatin1String("qrc:/"))) qmlProblems() << m;
        before(t, c, m);
    });
}

struct Whole {
    std::unique_ptr<wb::Services> services;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow* window = nullptr;
    wb::AppController* app = nullptr;
    wb::BoardController* board = nullptr;
    QString folder;
    qint64 mouseTime = 1000;

    explicit Whole(const QString& boards, QSize size = {1280, 800}) : folder(boards) { start(size); }
    ~Whole() { stop(); }
    void start(QSize size) {
        watchQml();
        services = std::make_unique<wb::Services>();
        wb::installAll(*services);
        services->library->setFolder(folder, false);
        engine = std::make_unique<QQmlApplicationEngine>();
        engine->setInitialProperties({{QStringLiteral("visible"), false}});
        engine->load(QUrl(QStringLiteral("qrc:/wb/ui/Main.qml")));
        if (engine->rootObjects().isEmpty()) qFatal("Main.qml does not load");
        window = qobject_cast<QQuickWindow*>(engine->rootObjects().first());
        window->resize(size);
        if (!showTestWindow(*window)) qFatal("window not exposed");
        app = engine->singletonInstance<wb::AppController*>("Whiteboard.Ui", "App");
        board = engine->singletonInstance<wb::BoardController*>("Whiteboard.Ui", "Board");
        if (!app || !board) qFatal("no controllers");
        QTest::qWait(100);
    }
    void stop() {                                   // in the order of main.cpp
        if (!services) return;
        if (window && !app->mayClose()) qFatal("not saved");
        engine.reset();
        services->library->shutdown();
        services.reset();
        window = nullptr; app = nullptr; board = nullptr;
    }
    bool isOpen() const { return board->isOpen(); }
    bool open(QUuid id) {
        app->openBoard(id.toString());
        return QTest::qWaitFor([&] { return isOpen() && !app->loading(); }, 10000) && (QTest::qWait(300), true);
    }
    wb::Document& doc() const { return board->session()->document(); }
    wb::ICanvas& canvas() const { return *board->canvas(); }
    QPointF at(QPointF p) const { return canvas().item()->mapToScene(canvas().toScreen(p)); }
    void mouse(QEvent::Type t, QPointF boardPos, Qt::KeyboardModifiers m = {}) {
        const QPointF p = at(boardPos);
        const bool move = t == QEvent::MouseMove;
        QMouseEvent e(t, p, p, window->mapToGlobal(p), move ? Qt::NoButton : Qt::LeftButton, t == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, m);
        e.setTimestamp(quint64(mouseTime += 6));
        QCoreApplication::sendEvent(window, &e);
    }
    void click(QPointF p) { mouseTime += 2000; mouse(QEvent::MouseButtonPress, p); mouse(QEvent::MouseButtonRelease, p); }
    void drag(QPointF a, QPointF b, Qt::KeyboardModifiers m = {}) {
        mouseTime += 2000;
        mouse(QEvent::MouseButtonPress, a, m);
        for (int i = 1; i <= 10; ++i) mouse(QEvent::MouseMove, a + (b - a) * i / 10, m);
        mouse(QEvent::MouseButtonRelease, b, m);
    }
    void type(const QString& s) {
        for (const QChar c : s) QTest::sendKeyEvent(QTest::Click, window, Qt::Key(c.toUpper().unicode()), QString(c), Qt::NoModifier);
        QCoreApplication::processEvents();
    }
    void key(Qt::Key k, Qt::KeyboardModifiers m = {}) { QTest::keyClick(window, k, m); QCoreApplication::processEvents(); }
    QImage settled() {                              // until everything that loads in the background is there
        QImage last;
        for (int same = 0, i = 0; same < 4 && i < 150; ++i) {
            QTest::qWait(50);
            const QImage now = window->grabWindow();
            same = now == last ? same + 1 : 0;
            last = now;
        }
        return last;
    }
};
inline double difference(const QImage& a, const QImage& b, int tolerance = 12) {   // share of pixels that differ visibly
    if (a.size() != b.size() || a.isNull()) return 1;
    qint64 n = 0;
    for (int y = 0; y < a.height(); ++y) for (int x = 0; x < a.width(); ++x) {
        const QRgb p = a.pixel(x, y), q = b.pixel(x, y);
        n += std::abs(qRed(p) - qRed(q)) > tolerance || std::abs(qGreen(p) - qGreen(q)) > tolerance || std::abs(qBlue(p) - qBlue(q)) > tolerance;
    }
    return double(n) / (double(a.width()) * a.height());
}
}  // namespace wbtest
