#include "AppController.h"
#include "ExportController.h"
#include "Images.h"
#include "SettingsController.h"
#include <QQmlEngine>

namespace wb {
namespace {
struct Ui {
    explicit Ui(Services& s) : board(s, events), exports(s, board), settings(*s.settings), app(s, events, board) { current = this; }
    ~Ui() { if (current == this) current = nullptr; }
    static inline Ui* current = nullptr;
    WindowEvents events;
    BoardController board;
    ExportController exports;
    SettingsController settings;
    AppController app;
};
template <auto Member> QObject* single(QQmlEngine* e, QJSEngine*) {
    if (!Ui::current) return nullptr;
    if (!e->imageProvider(QStringLiteral("wbicon"))) addImageProviders(e);
    QObject* o = &(Ui::current->*Member);
    QQmlEngine::setObjectOwnership(o, QQmlEngine::CppOwnership);
    return o;
}
}  // namespace

void installUi(Services& s) {
    Ui* const ui = s.make<Ui>(s);
    s.openFile = [ui](const QString& path) { ui->app.openFile(path); };
    PenPreview::services = &s;
    static const bool once = [] {
        constexpr const char* uri = "Whiteboard.Ui";
        qmlRegisterSingletonType<WindowEvents>(uri, 1, 0, "Events", single<&Ui::events>);
        qmlRegisterSingletonType<BoardController>(uri, 1, 0, "Board", single<&Ui::board>);
        qmlRegisterSingletonType<ExportController>(uri, 1, 0, "Exports", single<&Ui::exports>);
        qmlRegisterSingletonType<SettingsController>(uri, 1, 0, "Prefs", single<&Ui::settings>);
        qmlRegisterSingletonType<AppController>(uri, 1, 0, "App", single<&Ui::app>);
        qmlRegisterType<PenPreview>(uri, 1, 0, "PenPreview");
        qmlRegisterAnonymousType<PenList>(uri, 1);
        qmlRegisterAnonymousType<BoardsModel>(uri, 1);
        return true;
    }();
    Q_UNUSED(once)
}
}  // namespace wb
