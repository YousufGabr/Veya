#include "Branding.h"
#include "PdfiumThread.h"
#include "Services.h"
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>

int main(int argc, char** argv) {
    QGuiApplication::setApplicationName(QStringLiteral(WB_APP_ID));
    QGuiApplication::setApplicationDisplayName(QStringLiteral(WB_APP_NAME));
    QGuiApplication::setApplicationVersion(QStringLiteral(WB_APP_VERSION));
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QGuiApplication app(argc, argv);
    // A portable copy leaves nothing on the computer. Qt would keep its caches in the user's folder.
    if (QFileInfo::exists(QCoreApplication::applicationDirPath() + QStringLiteral("/portable.ini"))) {
        qputenv("QML_DISABLE_DISK_CACHE", "1");
        QCoreApplication::setAttribute(Qt::AA_DisableShaderDiskCache);
    }
    int code = 1;
    {
        wb::Services services;
        wb::installAll(services);
        {
            QQmlApplicationEngine engine;
            QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); },
                             Qt::QueuedConnection);
            // Not when a board is opened from Explorer: that one is wanted at once.
            engine.setInitialProperties({{QStringLiteral("intro"), app.arguments().size() < 2}});
            engine.load(QUrl(QStringLiteral("qrc:/wb/ui/Main.qml")));
            const QStringList given = app.arguments();
            if (!engine.rootObjects().isEmpty() && given.size() > 1 && services.openFile) services.openFile(given[1]);
            if (!engine.rootObjects().isEmpty()) code = app.exec();
        }
        if (services.library) services.library->shutdown();
    }
    wb::PdfiumThread::shutdown();
    return code;
}
