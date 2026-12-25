// integration_helper <data name> <folder> <board> <seed>: the complete app, used at random until it is killed.
// Prints "state <digest>" after every change and "saved" whenever everything is on disk.
#include "RandomUse.h"
#include <cstdio>
using namespace wb;
using namespace wbtest;

static void say(const QByteArray& s) { std::fwrite((s + "\n").constData(), 1, size_t(s.size() + 1), stdout); std::fflush(stdout); }

int main(int argc, char** argv) {
    QStandardPaths::setTestModeEnabled(true);
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QGuiApplication app(argc, argv);
    const QStringList a = app.arguments();
    QGuiApplication::setApplicationName(a.value(1));
    Whole w(a.value(2));
    if (!w.open(QUuid::fromString(a.value(3)))) return 2;
    IBoardSession& s = *w.board->session();
    const auto state = [&] { say("state " + digest(w.doc())); };
    state();
    QObject::connect(&w.doc(), &Document::changed, &app, state);
    QObject::connect(&s, &IBoardSession::saveStateChanged, &app, [&] { if (s.saveState() == SaveState::Saved) say("saved"); });
    say("ready");
    RandomUse use(w, a.value(4).toUInt());
    for (;;) use.step();
}
