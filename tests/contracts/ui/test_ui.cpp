#include "TestMain.h"
#include <QQmlApplicationEngine>
#include <QQuickWindow>
class T : public QObject {
    Q_OBJECT
private slots:
    void starts() {
        wbtest::Modules m;
        QStringList warnings;
        QQmlApplicationEngine e;
        connect(&e, &QQmlEngine::warnings, this, [&](const QList<QQmlError>& l) { for (const auto& w : l) warnings << w.toString(); });
        e.load(QUrl(QStringLiteral("qrc:/wb/ui/Main.qml")));
        QCOMPARE(e.rootObjects().size(), 1);
        auto* w = qobject_cast<QQuickWindow*>(e.rootObjects().first());
        QVERIFY(w);
        QVERIFY(QTest::qWaitForWindowExposed(w));
        QCOMPARE(w->rendererInterface()->graphicsApi(), QSGRendererInterface::Direct3D11);
        QVERIFY(!w->grabWindow().isNull());
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(u'\n')));
        w->close();
    }
};
WB_TEST_MAIN(T)
#include "test_ui.moc"
