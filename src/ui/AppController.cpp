#include "AppController.h"
#include "Branding.h"
#include "ExportController.h"
#include "KeyMap.h"
#include <QScreen>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QStandardPaths>
#include <QStyleHints>
#include <qt_windows.h>
#include <dwmapi.h>

namespace wb {
AppController::AppController(Services& s, WindowEvents& e, BoardController& b)
    : m_services(s), m_events(e), m_board(b), m_boards(*s.library) {
    readMotion();
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState st) { if (st == Qt::ApplicationActive) readMotion(); });
    applyTheme();
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, &AppController::darkChanged);
    connect(s.settings, &ISettings::changed, this, [this](const QString& key) { if (key == u"theme") applyTheme(); });
    const auto show = [this](const QString& text) { say(text); };
    connect(s.router, &IPointerRouter::message, this, show);
    connect(s.router, &IPointerRouter::penButtonSeen, &e, &WindowEvents::penButton);
    connect(s.import, &IContentImport::failed, this, show);
    connect(s.library, &IBoardLibrary::failed, this, show);
    connect(s.library, &IBoardLibrary::changed, this, &AppController::folderChanged);
    connect(s.library, &IBoardLibrary::folderProgress, this, [this](int done, int total) {
        m_folderProgress = done < total ? double(done) / total : -1;
        emit folderChanged();
    });
    connect(s.settings, &ISettings::changed, this, [this](const QString& key) { if (key.endsWith(u"Presets") || key.endsWith(u"Preset")) emit boardPresetsChanged(); });
    connect(&b, &BoardController::openChanged, this, &AppController::boardPresetsChanged);
    connect(&b, &BoardController::styleChanged, this, &AppController::boardPresetsChanged);
    connect(b.pens(), &PenList::edited, this, &AppController::boardPresetsChanged);
    connect(&b, &BoardController::liveNotice, this, show);
    connect(&b, &BoardController::liveExited, this, [this](const QString& msg) {
        if (m_board.isLiveRoom()) showHome();
        if (!msg.isEmpty()) say(msg);
    });
    connect(&b, &BoardController::liveCopiedToLocal, this, [this](const QString& idStr, bool replaced) {
        say(replaced ? tr("Replaced copy in My Boards.") : tr("Saved copy to My Boards."),
            tr("Open"), [this, idStr] { openLocalBoard(idStr); });
    });
}
AppController::~AppController() = default;

QString AppController::name() const { return QStringLiteral(WB_APP_NAME); }
QString AppController::version() const { return QStringLiteral(WB_APP_VERSION); }
QString AppController::extension() const { return QStringLiteral(WB_FILE_EXTENSION); }
QString AppController::folder() const { return QDir::toNativeSeparators(m_services.library->folder()); }

void AppController::readMotion() {
    BOOL on = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0);
    if (m_reducedMotion == !on) return;
    m_reducedMotion = !on;
    emit reducedMotionChanged();
}
// Told to Qt, so that title bars follow as well.
bool AppController::dark() { return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark; }
void AppController::applyTheme() {
    const ThemeMode m = m_services.settings->theme();
    QGuiApplication::styleHints()->setColorScheme(m == ThemeMode::Dark ? Qt::ColorScheme::Dark
                                                  : m == ThemeMode::Light ? Qt::ColorScheme::Light : Qt::ColorScheme::Unknown);
}
void AppController::attachWindow(QQuickWindow* w) {
    m_events.attach(w);
    m_window = w;
    if (w) {
        m_windowTimer.setSingleShot(true);
        m_windowTimer.setInterval(300);        // after the state has settled as well
        connect(&m_windowTimer, &QTimer::timeout, this, &AppController::windowMoved, Qt::UniqueConnection);
        for (auto signal : {&QWindow::xChanged, &QWindow::yChanged, &QWindow::widthChanged, &QWindow::heightChanged})
            connect(w, signal, &m_windowTimer, qOverload<>(&QTimer::start));
        connect(w, &QWindow::visibilityChanged, &m_windowTimer, qOverload<>(&QTimer::start));
        connect(qApp, &QCoreApplication::aboutToQuit, this, &AppController::saveWindowPlace, Qt::UniqueConnection);
        if (m_maximized && w->isVisible()) w->showMaximized();
    }
    if (!m_early.isEmpty()) QTimer::singleShot(0, this, [this] { say(std::exchange(m_early, {})); });
}

void AppController::tintTitleBar(const QColor& back, const QColor& text) {
    if (!m_window || !m_window->handle()) return;
    const HWND h = reinterpret_cast<HWND>(m_window->winId());
    const auto set = [h](DWORD what, const QColor& c) {
        const COLORREF v = RGB(c.red(), c.green(), c.blue());
        DwmSetWindowAttribute(h, what, &v, sizeof v);
    };
    set(35 /* DWMWA_CAPTION_COLOR */, back);
    set(36 /* DWMWA_TEXT_COLOR */, text);
}

// Saved as "x y width height" and "maximized". Without a saved place, or if its screen is gone: in the middle.
QRect AppController::windowPlace() {
    const QStringList p = m_services.settings->windowPlace().split(u' ');
    const QRect saved(p.value(0).toInt(), p.value(1).toInt(), p.value(2).toInt(), p.value(3).toInt());
    m_maximized = p.size() > 4;
    for (const QScreen* s : QGuiApplication::screens()) {
        const QRect a = s->availableGeometry(), seen = a & saved;
        if (seen.width() >= 200 && seen.height() >= 200 && saved.width() <= a.width() + 40 && saved.height() <= a.height() + 40 && saved.top() >= a.top()) return m_place = saved;
    }
    const QRect a = QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->availableGeometry() : QRect(0, 0, 1280, 820);
    QRect r(0, 0, std::min(1280, a.width() * 9 / 10), std::min(820, a.height() * 88 / 100));
    r.moveCenter(a.center());
    return m_place = r;
}
void AppController::windowMoved() {
    if (!m_window) return;
    if (m_window->visibility() == QWindow::Windowed) { m_place = m_window->geometry(); m_maximized = false; }
    else if (m_window->visibility() == QWindow::Maximized) m_maximized = true;
}
void AppController::saveWindowPlace() {
    if (m_windowTimer.isActive()) windowMoved();
    if (!m_window || !m_place.isValid()) return;
    m_services.settings->setWindowPlace(QStringLiteral("%1 %2 %3 %4%5").arg(m_place.x()).arg(m_place.y()).arg(m_place.width()).arg(m_place.height())
                                            .arg(m_maximized ? QStringLiteral(" maximized") : QString()));
}

void AppController::setScreen(const QString& s) {
    if (s == m_screen) return;
    m_screen = s;
    m_boards.setActive(s == u"home");
    emit screenChanged();
}
void AppController::setSettingsPage(int page) {
    if (page == m_settingsPage) return;
    m_settingsPage = page;
    emit settingsPageChanged();
}
void AppController::setLoading(bool l) {
    if (l == m_loading) return;
    m_loading = l;
    emit loadingChanged();
}

// ---- opening

template <class P> static P chosen(const QVector<P>& all, int index, QUuid standard) {
    if (index < 0) for (const P& p : all) if (p.id == standard) return p;
    return all.value(index, all.value(0));
}
void AppController::createBoard(int background, int pens) {
    if (m_loading || m_board.isOpen()) return;
    const ISettings& s = *m_services.settings;
    const auto r = m_services.library->create(tr("Untitled board"), chosen(s.backgroundPresets(), background, s.defaultBackgroundPreset()).style,
                                              chosen(s.penPresets(), pens, s.defaultPenPreset()).pens);
    if (!r) { emit problem(QStringLiteral("failed"), r.error, {}, {}); return; }
    openBoard(r.value->toString());
}

// ---- presets of the open board

// The first one that matches; the one used last, then the default one, are preferred.
template <class P, class F> static int matching(const QVector<P>& all, QUuid used, QUuid standard, F matches) {
    int found = -1;
    for (int i = 0; i < all.size(); ++i) {
        if (!matches(all[i])) continue;
        if (all[i].id == used) return i;
        if (found < 0 || all[i].id == standard) found = i;
    }
    return found;
}
int AppController::boardBackground() const {
    if (!m_board.isOpen()) return -1;
    const BoardStyle now = m_board.session()->document().style();
    const ISettings& s = *m_services.settings;
    return matching(s.backgroundPresets(), m_usedBackground, s.defaultBackgroundPreset(), [&](const BackgroundPreset& p) {
        // Without a pattern its spacing and opacity cannot be seen.
        return p.style.background == now.background && p.style.pattern == now.pattern && (now.pattern == Pattern::None || (p.style.spacing == now.spacing && p.style.opacity == now.opacity));
    });
}
int AppController::boardPens() const {
    if (!m_board.isOpen()) return -1;
    const auto& now = m_board.pens()->pens();
    const ISettings& s = *m_services.settings;
    return matching(s.penPresets(), m_usedPens, s.defaultPenPreset(), [&](const PenPreset& p) {
        return std::equal(p.pens.begin(), p.pens.end(), now.begin(), now.end(), [](const PenProfile& a, const PenProfile& b) {
            return a.name == b.name && a.texture == b.texture && a.thickness == b.thickness && a.color == b.color;   // not the ids
        });
    });
}
void AppController::useBackgroundPreset(int i) {
    const auto all = m_services.settings->backgroundPresets();
    if (!m_board.isOpen() || m_board.readOnly() || i < 0 || i >= all.size()) return;
    m_usedBackground = all[i].id;
    m_board.setStyle(all[i].style);
    emit boardPresetsChanged();
}
void AppController::usePenPreset(int i) {
    const auto all = m_services.settings->penPresets();
    if (!m_board.isOpen() || m_board.readOnly() || i < 0 || i >= all.size()) return;
    const auto session = m_board.session();
    const auto before = session->pens();
    const bool lost = boardPens() < 0;             // changed on this board only, so nothing else has them
    m_usedPens = all[i].id;
    session->setPens(all[i].pens);
    emit boardPresetsChanged();
    if (!lost) return;
    say(tr("The pens of this board were replaced."), tr("Undo"), [this, before, id = session->boardId()] {
        if (m_board.isOpen() && !m_board.readOnly() && m_board.session()->boardId() == id) m_board.session()->setPens(before);
    });
}

void AppController::openBoard(const QString& id) {
    if (m_loading || m_board.isOpen()) return;
    m_pendingPreview.reset();
    m_pendingPreviewMeta = {};
    m_pending = QUuid::fromString(id);
    setLoading(true);
    setScreen(QStringLiteral("board"));    // its canvas calls attachCanvas
}

void AppController::openLocalBoard(const QString& id) {
    if (m_loading) return;
    if (m_board.isOpen()) {
        if (!m_board.isCloudPreview() && !m_board.isLiveRoom()) return;
        m_board.end();
        m_pendingPreview.reset();
        m_pendingPreviewMeta = {};
        m_pendingLive.reset();
        m_pending = QUuid::fromString(id);
        setLoading(true);
        if (m_board.canvas()) openPending();
        else setScreen(QStringLiteral("board"));
        return;
    }
    openBoard(id);
}

void AppController::openPreviewSession(std::shared_ptr<IBoardSession> session, const SharedBoard& meta) {
    if (!session || m_loading) return;
    if (m_board.isOpen()) {
        if (!m_board.isCloudPreview() && !m_board.isLiveRoom()) return;
        m_board.end();
    }
    m_pending = {};
    m_pendingLive.reset();
    m_pendingPreview = std::move(session);
    m_pendingPreviewMeta = meta;
    setLoading(true);
    if (m_screen == u"board" && m_board.canvas()) {
        openPending();
    } else {
        setScreen(QStringLiteral("board"));
    }
}

void AppController::openLiveSession(std::shared_ptr<ILiveSession> session) {
    if (!session || m_loading) return;
    if (m_board.isOpen()) {
        if (!m_board.isCloudPreview() && !m_board.isLiveRoom()) {
            m_board.finishAndFlush();
        }
        m_board.end();
    }
    m_pending = {};
    m_pendingPreview.reset();
    m_pendingPreviewMeta = {};
    m_pendingLive = std::move(session);
    setLoading(true);
    if (m_screen == u"board" && m_board.canvas()) {
        openPending();
    } else {
        setScreen(QStringLiteral("board"));
    }
}

void AppController::openFile(const QString& path) {
    if (m_loading || m_board.isOpen()) return;
    const auto r = m_services.library->openFile(path);
    if (r) openBoard(r.value->toString());
    else emit problem(QStringLiteral("failed"), r.error, {}, {});
}

void AppController::attachCanvas(QQuickItem* canvas) {
    m_board.setCanvas(canvas);
    if (!canvas || !m_loading) return;
    // Opening blocks this thread. One frame first, so that the loading display can appear meanwhile;
    // its animation runs on the render thread.
    auto* wait = new QObject(this);
    const auto go = [this, wait] { wait->deleteLater(); disconnect(wait); openPending(); };
    auto* t = new QTimer(wait);
    t->setSingleShot(true);
    connect(t, &QTimer::timeout, wait, go);
    t->start(100);
    if (QQuickWindow* w = canvas->window()) connect(w, &QQuickWindow::frameSwapped, wait, go, Qt::QueuedConnection);
}

void AppController::openPending() {
    if (!m_loading) return;
    if (!m_board.canvas()) {
        m_pendingPreview.reset();
        m_pendingPreviewMeta = {};
        m_pendingLive.reset();
        setLoading(false);
        setScreen(QStringLiteral("home"));
        return;
    }
    if (m_pendingLive) {
        auto live = std::move(m_pendingLive);
        m_board.beginLive(std::move(live));
        setLoading(false);
        return;
    }
    if (m_pendingPreview) {
        auto preview = std::move(m_pendingPreview);
        const SharedBoard meta = std::exchange(m_pendingPreviewMeta, {});
        m_board.beginPreview(std::move(preview), meta);
        setLoading(false);
        return;
    }
    const QString id = m_pending.toString(QUuid::WithoutBraces);
    OpenResult r = m_services.library->open(m_pending);
    if (!r.session) {
        setLoading(false);
        setScreen(QStringLiteral("home"));
        QString backup, kind = QStringLiteral("failed"), text = r.error;
        if (r.problem == OpenProblem::Damaged) {
            kind = QStringLiteral("damaged");
            if (const auto t = m_services.library->newestBackup(m_pending)) backup = BoardsModel::dateText(*t);
        } else if (r.problem == OpenProblem::InUse) {
            kind = QStringLiteral("inUse");
        }
        emit problem(kind, text, id, backup);
        return;
    }
    m_board.begin(r.session);
    setLoading(false);
    if (!r.error.isEmpty()) say(r.error);  // e.g. single damaged objects, or a board from a newer version
    else if (m_board.readOnly()) say(tr("This board can be viewed, but not changed."));
}

void AppController::restoreBackup(const QString& id) {
    const auto r = m_services.library->restoreBackup(QUuid::fromString(id));
    if (r) openBoard(r.value->toString());
    else emit problem(QStringLiteral("failed"), r.error, {}, {});
}

// ---- leaving

void AppController::showSettings() { showSettingsPage(0); }

void AppController::showSettingsPage(int page) {
    if (m_board.isOpen() || m_loading) return;
    setSettingsPage(page);
    setScreen(QStringLiteral("settings"));
}

void AppController::showHome() {
    if (m_loading || m_leaving) return;
    if (!m_board.isOpen()) { setScreen(QStringLiteral("home")); return; }
    emit m_events.closePopups();
    if (m_board.isCloudPreview() || m_board.isLiveRoom()) {
        m_board.end();
        setScreen(QStringLiteral("home"));
        return;
    }
    if (!m_board.finishAndFlush()) {
        m_closingWindow = false;
        emit problem(QStringLiteral("notSaved"), m_board.saveError(), {}, {});
        return;
    }
    m_leaving = true;
    m_board.takeThumbnail([this] { finishLeaving(); });
}
void AppController::finishLeaving() {
    const auto leave = [this] {
        if (!m_leaving) return;
        m_leaving = false;
        m_board.end();
        setScreen(QStringLiteral("home"));
    };
    if (m_reducedMotion || m_closingWindow || !m_window || !m_window->isExposed()) { leave(); return; }
    // The interface keeps a picture of the board, which fades away after the board is closed. That takes one frame.
    emit boardLeaves();
    connect(m_window, &QQuickWindow::frameSwapped, this, leave, Qt::ConnectionType(Qt::QueuedConnection | Qt::SingleShotConnection));
    QTimer::singleShot(100, this, leave);
    m_window->update();
}
void AppController::leaveAnyway() {
    m_board.end();
    setScreen(QStringLiteral("home"));
    if (!m_closingWindow) return;
    m_force = true;
    emit closeWindow();
}
bool AppController::mayClose() {
    if (m_force || !m_board.isOpen()) return true;
    if (m_board.isCloudPreview() || m_board.isLiveRoom()) {
        m_board.end();
        return true;
    }
    m_closingWindow = true;
    if (!m_board.finishAndFlush()) {
        emit problem(QStringLiteral("notSaved"), m_board.saveError(), {}, {});
        return false;
    }
    QEventLoop loop;                       // everything is saved; the picture takes at most half a second
    bool done = false;
    m_board.takeThumbnail([&] { done = true; loop.quit(); });
    if (!done) loop.exec(QEventLoop::ExcludeUserInputEvents);
    m_board.end();
    return true;
}

// ---- library

void AppController::renameBoard(const QString& id, const QString& title) {
    if (!title.trimmed().isEmpty()) m_services.library->rename(QUuid::fromString(id), title.trimmed());
}
void AppController::removeBoard(const QString& id) {
    const QUuid u = QUuid::fromString(id);
    const int i = m_boards.indexOf(id);
    if (i < 0) return;                     // its file went away while the question was shown
    const QString title = m_boards.data(m_boards.index(i), BoardsModel::Title).toString();
    m_services.library->remove(u);
    say(tr("“%1” was deleted").arg(title), tr("Undo"), [this, u] { m_services.library->undoRemove(u); });
}
void AppController::revealBoard(const QString& id) {
    const QUuid u = QUuid::fromString(id);
    for (const BoardInfo& b : m_services.library->boards()) {
        if (b.id != u) continue;
        if (QFile::exists(b.path)) { showInExplorer(b.path); return; }   // for a missing file Explorer would open some other folder
        break;
    }
    say(tr("The file of this board was not found."));
}
void AppController::setFolder(const QUrl& u, bool move) {
    if (u.isLocalFile()) m_services.library->setFolder(u.toLocalFile(), move);
    emit folderChanged();
}
QUrl AppController::suggestedCopy() const {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    return QUrl::fromLocalFile(QDir(dir).filePath(safeFileName(m_board.title()) + QStringLiteral("." WB_FILE_EXTENSION)));
}
void AppController::saveCopy(const QUrl& u) {
    if (!m_board.session() || !u.isLocalFile()) return;
    QString path = u.toLocalFile();
    if (!path.endsWith(QStringLiteral("." WB_FILE_EXTENSION), Qt::CaseInsensitive)) path += QStringLiteral("." WB_FILE_EXTENSION);
    say(m_board.session()->saveCopyTo(path) ? tr("A copy was saved: %1").arg(QDir::toNativeSeparators(path))
                                            : tr("The copy could not be saved there."));
}

// ---- small things

void AppController::say(const QString& text, const QString& action, std::function<void()> run) {
    if (!m_events.window()) { m_early = text; return; }
    m_action = std::move(run);
    emit message(text, action);
}
void AppController::messageAction() { if (const auto f = std::exchange(m_action, nullptr)) f(); }
bool AppController::exists(const QString& url) { return QFile::exists(u':' + QUrl(url).path()); }
static QString readText(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}
QString AppController::licence() { return readText(QStringLiteral(":/wb/ui/LICENSE")); }
QString AppController::notices() {
    QStringList out;
    const QDir d(QStringLiteral(":/wb/ui/notices"));
    for (const QString& f : d.entryList({QStringLiteral("*.txt")}, QDir::Files, QDir::Name)) out << readText(d.filePath(f)).trimmed();
    return out.join(QStringLiteral("\n\n————————————————————\n\n"));
}
QStringList AppController::fontFamilies() {
    QStringList v = QFontDatabase::families();
    v.removeIf([](const QString& f) { return f.startsWith(u'@') || QFontDatabase::isPrivateFamily(f) || !QFontDatabase::isSmoothlyScalable(f); });
    return v;
}
QString AppController::shortcut(const QString& id) { return shortcutText(id); }
}  // namespace wb
