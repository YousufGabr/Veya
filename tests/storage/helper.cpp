// storage_helper <mode> <arguments>. See the tests that start it.
#include "StorageTest.h"
#include <cstdio>
using namespace wb;
using namespace wbtest;

static void say(const QByteArray& s) { std::fwrite((s + "\n").constData(), 1, size_t(s.size() + 1), stdout); std::fflush(stdout); }

int main(int argc, char** argv) {
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication app(argc, argv);
    const QStringList a = app.arguments();
    const QString mode = a.value(1), root = a.value(2);
    if (mode == u"portable") {               // as in the app: finds its folders itself
        QCoreApplication::setApplicationName(root);
        const Paths p = Paths::detect(QCoreApplication::applicationDirPath());
        App x(p);
        AssetMap assets;
        const QUuid id = x.add(oneOfEach(assets), assets);
        { const auto s = x.open(id); addStroke(s->document(), 5); s->setThumbnail(QImage(200, 100, QImage::Format_RGB32)); }
        x.settings.setScribbleToErase(false);
        x.library.shutdown();
        say(p.portable ? "portable" : "installed");
        return 0;
    }
    const Paths p = Paths::portableIn(root);
    App x(p);
    if (mode == u"write") {                  // confirms every step once it is on disk; is killed at some point
        const auto s = x.open(QUuid::fromString(a.value(3)));
        if (!s) return 2;
        Document& d = s->document();
        int n = d.count() / 2;
        say("ready");
        for (;; ++n) {
            // Two objects with the same mark, and the mark in the style: all or nothing.
            const auto one = emoji({double(n), 0}), two = emoji({double(n), 100});
            d.apply({QStringLiteral("pair"), {{nullptr, one}, {nullptr, two}}, std::pair{d.style(), BoardStyle{0xff000000u | uint(n + 1), Pattern::Dots, 20}}, {}});
            if (n % 7 == 3) s->assets().put(QByteArray(200000, char(n)), QStringLiteral("x/y"));
            if (n % 3 == 0) { if (!s->flush(10000)) return 3; say("saved " + QByteArray::number(n + 1)); }
            else if (n % 5 == 0) app.processEvents(QEventLoop::AllEvents, 20);
        }
    }
    if (mode == u"hold") {
        const auto s = x.open(QUuid::fromString(a.value(3)));
        if (!s) return 2;
        addStroke(s->document(), 1);
        s->flush(5000);
        say("open");
        std::getchar();
        return 0;
    }
    if (mode == u"move") {
        QObject::connect(&x.library, &IBoardLibrary::folderProgress, &app, [&](int done, int total) {
            say("moved " + QByteArray::number(done));
            if (done == total) app.quit();
        });
        x.library.setFolder(a.value(3), true);
        return app.exec();
    }
    return 1;
}
