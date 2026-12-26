// WB_TEST_MAIN(Class): a Qt Test program with a QGuiApplication, private folders and all modules' defaults.
#pragma once
#include "PdfiumThread.h"
#include "Services.h"
#include <QDir>
#include <QGuiApplication>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QScreen>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

namespace wbtest {
// Shows a window for tests: in the corner of the screen with 2 pixels visible, never taking the focus.
// (Windows completely outside the screen are not drawn.)
inline bool showTestWindow(QWindow& w) {
    w.setFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
    const QRect r = QGuiApplication::primaryScreen()->geometry();
    w.setPosition(r.right() - 1, r.bottom() - 1);
    w.show();
    return QTest::qWaitForWindowExposed(&w);
}
template <class T> int run(int argc, char** argv) {
    qputenv("QT_ASSUME_STDERR_HAS_CONSOLE", "1");      // otherwise Qt Test prints nothing into pipes
    QStandardPaths::setTestModeEnabled(true);          // never the user's real folders
    QGuiApplication::setApplicationName(QStringLiteral("WhiteboardTest-%1").arg(QCoreApplication::applicationPid()));
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QGuiApplication app(argc, argv);
    int code;
    { T test; code = QTest::qExec(&test, argc, argv); }
    wb::PdfiumThread::shutdown();
    return code;
}
// All modules, with the storage folder in a temporary place, and settings and backups that start empty.
struct Modules {
    QTemporaryDir dir;
    wb::Services services;
    Modules() { clear(); wb::installAll(services); services.library->setFolder(dir.filePath(QStringLiteral("Boards")), false); }
    ~Modules() {
        services.library->shutdown();
        clear();
    }
    static void clear() {                               // Qt's test folders of this program, never the user's
        if (!QStandardPaths::isTestModeEnabled()) qFatal("not in test mode");
        for (auto l : {QStandardPaths::AppDataLocation, QStandardPaths::AppLocalDataLocation}) {
            const QString d = QStandardPaths::writableLocation(l);
            if (d.contains(QLatin1String("qttest"))) QDir(d).removeRecursively();
        }
    }
    std::shared_ptr<wb::IBoardSession> board(const wb::BoardSnapshot& s = {}, const wb::AssetMap& a = {}) {
        wb::BoardSnapshot b = s;
        if (b.pens.isEmpty()) b.pens = services.settings->penPresets().first().pens;
        if (b.title.isEmpty()) b.title = QStringLiteral("Test");
        const auto id = services.library->add(b, a);
        return id ? services.library->open(*id.value).session : nullptr;
    }
};
}  // namespace wbtest
#define WB_TEST_MAIN(T) int main(int argc, char** argv) { return wbtest::run<T>(argc, argv); }
