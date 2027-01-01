#include "AppController.h"
#include "CloudController.h"
#include "ExportController.h"
#include "Images.h"
#include "FlowLine.h"
#include "SettingsController.h"
#include "UpdateController.h"
#include <QQmlEngine>

namespace wb {
namespace {
struct Ui {
    explicit Ui(Services& s)
        : board(s, events), exports(s, board), settings(*s.settings), app(s, events, board), cloud(s, app, board),
          updates(*s.settings, app) {
        current = this;
    }
    ~Ui() { if (current == this) current = nullptr; }
    static inline Ui* current = nullptr;
    WindowEvents events;
    BoardController board;
    ExportController exports;
    SettingsController settings;
    AppController app;
    CloudController cloud;
    UpdateController updates;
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
        qmlRegisterSingletonType<CloudController>(uri, 1, 0, "Cloud", single<&Ui::cloud>);
        qmlRegisterSingletonType<UpdateController>(uri, 1, 0, "Updates", single<&Ui::updates>);
        qmlRegisterType<PenPreview>(uri, 1, 0, "PenPreview");
        qmlRegisterType<FlowLine>(uri, 1, 0, "FlowLine");
        qmlRegisterAnonymousType<PenList>(uri, 1);
        qmlRegisterAnonymousType<PresetList>(uri, 1);
        qmlRegisterAnonymousType<BoardsModel>(uri, 1);
        qmlRegisterAnonymousType<GroupsModel>(uri, 1);
        qmlRegisterAnonymousType<SharedBoardsModel>(uri, 1);
        return true;
    }();
    Q_UNUSED(once)
}
}  // namespace wb
