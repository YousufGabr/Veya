// The real interface in a window in the corner of the screen, over stand-ins whose state a test can set.
#pragma once
#include "BoardFactory.h"
#include "TestMain.h"
#ifndef WB_REAL_CLOUD
#include "FakeCloud.h"
#endif
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QAccessible>
#include <QDateTime>
#include <QThread>
#include <atomic>
#include <functional>

namespace wbtest {
using namespace wb;

class TestSession final : public IBoardSession {
public:
    explicit TestSession(std::shared_ptr<IBoardSession> r) : real(std::move(r)) {
        connect(real.get(), &IBoardSession::titleChanged, this, &IBoardSession::titleChanged);
        connect(real.get(), &IBoardSession::pensChanged, this, &IBoardSession::pensChanged);
    }
    QUuid boardId() const override { return real->boardId(); }
    bool readOnly() const override { return viewOnly; }
    Document& document() override { return real->document(); }
    IAssetStore& assets() override { return real->assets(); }
    QString title() const override { return real->title(); }
    QVector<PenProfile> pens() const override { return real->pens(); }
    void setPens(QVector<PenProfile> p) override { real->setPens(p); }
    Viewport viewport() const override { return real->viewport(); }
    void setViewport(Viewport v) override { real->setViewport(v); }
    void setThumbnail(const QImage& i) override { real->setThumbnail(i); }
    BoardSnapshot snapshot() const override { return real->snapshot(); }
    SaveState saveState() const override { return state; }
    QString saveError() const override { return state == SaveState::Failing ? QStringLiteral("The disk is full.") : QString(); }
    bool saveCopyTo(const QString& p) override { copies << p; return true; }
    bool flush(int ms) override { return real->flush(ms) && state != SaveState::Failing; }
    void set(SaveState s) { state = s; emit saveStateChanged(); }
    std::shared_ptr<IBoardSession> real;
    SaveState state = SaveState::Saved;
    bool viewOnly = false;
    QStringList copies;
};

class TestLibrary final : public IBoardLibrary {
public:
    explicit TestLibrary(IBoardLibrary& r) : real(r) {
        connect(&r, &IBoardLibrary::changed, this, &IBoardLibrary::changed);
    }
    QString folder() const override { return QStringLiteral("C:/Users/Someone/Documents/Veya"); }
    QVector<BoardInfo> boards() const override {
        auto v = real.boards();
        for (auto& b : v) if (dates.contains(b.id)) b.modified = dates.value(b.id);
        std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.modified > b.modified; });
        return v;
    }
    Result<QUuid> create(const QString& t, const BoardStyle& s, const QVector<PenProfile>& p) override { return real.create(t, s, p); }
    Result<QUuid> add(const BoardSnapshot& s, const AssetMap& a, const QByteArray& thumb = {}) override { return real.add(s, a, thumb); }
    Result<QUuid> replace(QUuid id, const BoardSnapshot& s, const AssetMap& a, const QByteArray& thumb = {}) override { return real.replace(id, s, a, thumb); }
    OpenResult open(QUuid id) override {
        if (openDelayMs) QThread::msleep(ulong(openDelayMs));
        if (problem != OpenProblem::None) return {nullptr, problem, problemText};
        OpenResult r = real.open(id);
        if (!r.session) return r;
        auto s = std::make_shared<TestSession>(r.session);
        s->viewOnly = viewOnly;
        session = s;
        return {s, OpenProblem::None, problemText};
    }
    Result<QUuid> openFile(const QString& p) override { return real.openFile(p); }
    bool rename(QUuid id, const QString& t) override { return real.rename(id, t); }
    void remove(QUuid id) override { real.remove(id); }
    void undoRemove(QUuid id) override { real.undoRemove(id); }
    void setFolder(const QString& f, bool m) override { folders << f + (m ? "|move" : "|keep"); }
    std::optional<qint64> newestBackup(QUuid) const override { return backup; }
    Result<QUuid> restoreBackup(QUuid id) override { problem = OpenProblem::None; ++restored; return {id, {}}; }
    void shutdown() override { real.shutdown(); }
    IBoardLibrary& real;
    std::weak_ptr<TestSession> session;
    QHash<QUuid, qint64> dates;
    QStringList folders;
    OpenProblem problem = OpenProblem::None;
    QString problemText;
    std::optional<qint64> backup;
    int restored = 0, openDelayMs = 0;
    bool viewOnly = false;
};

class TestText final : public ITextEditing {
public:
    void setContext(ToolContext* c) override { if (!c) commit(); context = c; }
    void begin(ObjectId id) override { m_id = id; m_active = true; emit changed(); }
    void commit() override { if (!m_active) return; m_active = false; ++commits; emit changed(); }
    bool active() const override { return m_active; }
    ObjectId current() const override { return m_id; }
    TextRun currentFormat() const override { return format; }
    void applyFormat(const QVariantMap& m) override {
        applied << m;
        if (m.contains("family")) format.family = m["family"].toString();
        if (m.contains("size")) format.size = m["size"].toFloat();
        if (m.contains("bold")) format.bold = m["bold"].toBool();
        if (m.contains("italic")) format.italic = m["italic"].toBool();
        if (m.contains("underline")) format.underline = m["underline"].toBool();
        if (m.contains("color")) format.color = m["color"].toUInt();
        emit changed();
    }
    ToolContext* context = nullptr;
    QList<QVariantMap> applied;
    TextRun format;
    int commits = 0;
private:
    ObjectId m_id;
    bool m_active = false;
};

class TestRouter final : public IPointerRouter {
public:
    explicit TestRouter(IPointerRouter& r) : real(r) { connect(&r, &IPointerRouter::toolChanged, this, &IPointerRouter::toolChanged); }
    void tell(const QString& s) { emit message(s); }
    void press(int button) { emit penButtonSeen(button); }
    void attach(QQuickWindow* w, ToolContext* c) override { context = c; real.attach(w, c); }
    ToolId tool(Device d) const override { return real.tool(d); }
    void setTool(Device d, ToolId t, QVariantMap o) override { real.setTool(d, t, o); }
    QVariantMap toolOptions(Device d) const override { return real.toolOptions(d); }
    Device lastUiDevice() const override { return device; }
    bool tabletSeen() const override { return seen; }
    bool cancelGesture() override { return real.cancelGesture(); }
    void setSeen() { seen = true; emit tabletSeenChanged(); }
    IPointerRouter& real;
    ToolContext* context = nullptr;
    Device device = Device::Mouse;
    bool seen = false;
};

inline QStringList g_warnings;
inline QtMessageHandler g_previous = nullptr;
inline void collect(QtMsgType t, const QMessageLogContext& c, const QString& m) {
    // Any other program may hold the Windows clipboard for a moment; Qt then says so and tries again.
    const bool clipboardTaken = qstrcmp(c.category, "qt.qpa.mime") == 0 && m.endsWith(QLatin1String("to obtain clipboard."));
    if (t != QtDebugMsg && t != QtInfoMsg && !clipboardTaken) g_warnings << m;
    if (g_previous) g_previous(t, c, m);
}

// Can keep an export running until it is cancelled.
class TestExporter final : public IExporter {
public:
    explicit TestExporter(IExporter& r) : real(r) {
        connect(&r, &IExporter::progress, this, &IExporter::progress);
        connect(&r, &IExporter::finished, this, &IExporter::finished);
        connect(&r, &IExporter::failed, this, &IExporter::failed);
    }
    ExportPlan plan(const BoardSnapshot& s, const ExportOptions& o) const override {
        ExportPlan p = real.plan(s, o);
        if (!note.isEmpty()) { p.reduced = true; p.note = note; p.pixels = {}; }
        return p;
    }
    void start(BoardSnapshot s, IAssetStore& a, ExportOptions o) override { ++starts; if (refuse) emit failed(QStringLiteral("Not possible.")); else if (hold) held = o.path; else real.start(std::move(s), a, std::move(o)); }
    void cancel() override {
        if (held.isEmpty()) { real.cancel(); return; }
        const QString path = std::exchange(held, {});
        if (finishInCancel) emit finished(path);
    }
    bool busy() const override { return !held.isEmpty() || real.busy(); }
    IExporter& real;
    bool refuse = false, hold = false, finishInCancel = false;
    QString held, note;
    int starts = 0;
};

struct UiTest {
    QTemporaryDir dir;                     // every test starts without boards and settings, also with the real storage
    bool hadLinksPath = false;
    QByteArray prevLinksPath;
    bool hadDisableUpdateCheck = false;
    QByteArray prevDisableUpdateCheck;
    Services services;
    TestLibrary* library = nullptr;
    TestText* text = nullptr;
    TestRouter* router = nullptr;
    TestExporter* exporter = nullptr;
#ifndef WB_REAL_CLOUD
    FakeCloudService* cloud = nullptr;
#endif
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow* window = nullptr;

    explicit UiTest(QSize size = {1200, 760}, const QString& early = {}, bool dark = qEnvironmentVariableIsSet("WB_DARK")) {
        g_warnings.clear();
        g_previous = qInstallMessageHandler(collect);
        Services& s = services;
        Modules::clear();
        installStorage(s);
        s.library->setFolder(dir.filePath("Boards"), false);
        s.library = library = s.make<TestLibrary>(*s.library);
        installInk(s); installRecognize(s); installText(s);
        s.textEditing = text = s.make<TestText>();
        installContent(s); installRender(s); installEdit(s); installExport(s); installInput(s);
        hadLinksPath = qEnvironmentVariableIsSet("WB_CLOUD_LINKS_PATH");
        prevLinksPath = qgetenv("WB_CLOUD_LINKS_PATH");
        qputenv("WB_CLOUD_LINKS_PATH", dir.filePath(QStringLiteral("cloud-links.json")).toUtf8());
        hadDisableUpdateCheck = qEnvironmentVariableIsSet("WB_DISABLE_UPDATE_CHECK");
        prevDisableUpdateCheck = qgetenv("WB_DISABLE_UPDATE_CHECK");
        qputenv("WB_DISABLE_UPDATE_CHECK", "1");
        installCloud(s);
        s.exporter = exporter = s.make<TestExporter>(*s.exporter);
        s.router = router = s.make<TestRouter>(*s.router);
#ifndef WB_REAL_CLOUD
        cloud = dynamic_cast<FakeCloudService*>(s.cloud);
#endif
        s.settings->setTheme(dark ? ThemeMode::Dark : ThemeMode::Light);   // not the computer's
        installUi(s);
        if (!early.isEmpty()) router->tell(early);
        start(size);
    }
    ~UiTest() {
        engine.reset();
        library->shutdown();
        Modules::clear();
        if (hadLinksPath) qputenv("WB_CLOUD_LINKS_PATH", prevLinksPath);
        else qunsetenv("WB_CLOUD_LINKS_PATH");
        if (hadDisableUpdateCheck) qputenv("WB_DISABLE_UPDATE_CHECK", prevDisableUpdateCheck);
        else qunsetenv("WB_DISABLE_UPDATE_CHECK");
        qInstallMessageHandler(g_previous);
    }

    void start(QSize size, QVariantMap more = {}) {
        engine = std::make_unique<QQmlApplicationEngine>();
        more[QStringLiteral("visible")] = false;
        engine->setInitialProperties(more);
        engine->load(QUrl(QStringLiteral("qrc:/wb/ui/Main.qml")));
        if (engine->rootObjects().isEmpty()) qFatal("Main.qml does not load");
        window = qobject_cast<QQuickWindow*>(engine->rootObjects().first());
        window->resize(size);
        if (!showTestWindow(*window)) qFatal("window not exposed");
        window->resize(size);
        settle();
    }

    // ---- looking
    static void walk(QQuickItem* i, const std::function<void(QQuickItem*)>& f) {
        if (!i->isVisible() || i->opacity() <= 0) return;
        f(i);
        for (QQuickItem* c : i->childItems()) walk(c, f);
    }
    QQuickItem* find(const QString& name) const {          // visible ones only; the newest if there are several
        QQuickItem* found = nullptr;
        walk(window->contentItem(), [&](QQuickItem* i) { if (i->objectName() == name) found = i; });
        return found;
    }
    QObject* popup(const QString& name) const {            // an open one if there are several
        const auto all = window->findChildren<QObject*>(name);
        for (QObject* p : all) if (p->property("visible").toBool()) return p;
        return all.value(0);
    }
    bool opened(const QString& name) const {               // waits for one that is just appearing
        (void)QTest::qWaitFor([&] { QObject* p = popup(name); return !p || !p->property("visible").toBool() || p->property("opened").toBool(); }, 1000);
        QObject* p = popup(name);
        return p && p->property("opened").toBool();
    }
    QRectF rect(QQuickItem* i) const { return i->mapRectToScene(QRectF(0, 0, i->width(), i->height())); }
    ICanvas* canvas() const { return dynamic_cast<ICanvas*>(find(QStringLiteral("canvas"))); }
    std::shared_ptr<TestSession> session() const { return library->session.lock(); }
    Document& doc() const { return session()->document(); }
    Selection& selection() const { return router->context->selection; }

    // ---- judging
    static bool isControl(QQuickItem* i) { return i->inherits("QQuickAbstractButton") || i->inherits("QQuickSlider") || i->inherits("QQuickComboBox") || i->inherits("QQuickTextField"); }
    static QString named(QQuickItem* root) {
        QStringList bad;
        walk(root, [&](QQuickItem* i) {
            if (!isControl(i)) return;
            QAccessibleInterface* a = QAccessible::queryAccessibleInterface(i);
            if (!a || a->text(QAccessible::Name).trimmed().isEmpty()) bad << QStringLiteral("%1 '%2'").arg(i->metaObject()->className(), i->objectName());
        });
        return bad.join(", ");
    }
    // Presses Tab until the focus comes back; returns the controls that were never reached.
    QString unreached(QQuickItem* root, const std::function<bool(QQuickItem*)>& skip = {}) {
        QSet<QQuickItem*> seen;
        for (int i = 0; i < 150; ++i) {
            key(Qt::Key_Tab);
            QQuickItem* f = window->activeFocusItem();
            if (!f) break;
            seen << f;
        }
        QStringList bad;
        walk(root, [&](QQuickItem* i) {
            if (isControl(i) && i->isEnabled() && !seen.contains(i) && !(skip && skip(i))) bad << i->objectName() + "/" + i->metaObject()->className();
        });
        return bad.join(", ");
    }
    QString layoutProblems() const {
        QStringList bad;
        const QRectF all(0, 0, window->width(), window->height());
        walk(window->contentItem(), [&](QQuickItem* i) {
            // parts of scrolling lists may be outside
            for (QQuickItem* p = i; p; p = p->parentItem()) if (p->inherits("QQuickFlickable")) return;
            const bool control = i->inherits("QQuickAbstractButton") || i->inherits("QQuickSlider") || i->inherits("QQuickTextField");
            if (control && i->width() > 0 && !all.adjusted(-1, -1, 1, 1).contains(rect(i))) bad << i->objectName() + " leaves the window";
            if (i->inherits("QQuickText") && i->width() > 0 && i->property("elide").toInt() == Qt::ElideNone && i->implicitWidth() > i->width() + 1.5 &&
                i->property("wrapMode").toInt() == 0) bad << "cut: " + i->property("text").toString();
        });
        QList<std::pair<QString, QRectF>> bars;
        for (const char* n : {"titleBar", "actionBar", "toolbar", "zoomBar", "selectionBar", "saveFailure"}) if (auto* i = find(n)) bars << std::pair(QString(n), rect(i));
        for (qsizetype a = 0; a < bars.size(); ++a) for (qsizetype b = a + 1; b < bars.size(); ++b)
            if (bars[a].second.intersects(bars[b].second)) bad << bars[a].first + " covers " + bars[b].first;
        return bad.join("; ");
    }

    // ---- doing
    void settle(int ms = 380) { QTest::qWait(ms); }        // longer than any animation
    void clickAt(QPointF p, Qt::MouseButton b = Qt::LeftButton) {
        QTest::mouseMove(window, p.toPoint());
        QTest::mouseClick(window, b, {}, p.toPoint());
        QCoreApplication::processEvents();
    }
    bool click(const QString& name, Qt::MouseButton b = Qt::LeftButton) {
        QQuickItem* i = find(name);
        if (!i || !i->isEnabled()) { qWarning("cannot click %s", qPrintable(name)); return false; }
        const QPointF at = rect(i).center();
        if (!QRectF(0, 0, window->width(), window->height()).contains(at)) { qWarning("outside: %s", qPrintable(name)); return false; }
        clickAt(at, b);
        settle();
        return true;
    }
    void drag(QPointF a, QPointF b) {
        QTest::mouseMove(window, a.toPoint());
        QTest::mousePress(window, Qt::LeftButton, {}, a.toPoint());
        for (int i = 1; i <= 8; ++i) QTest::mouseMove(window, (a + (b - a) * i / 8).toPoint(), 2);
        QTest::mouseRelease(window, Qt::LeftButton, {}, b.toPoint());
        settle(50);
    }
    void key(int k, Qt::KeyboardModifiers m = {}) { QTest::keyClick(window, Qt::Key(k), m); QCoreApplication::processEvents(); }
    void type(const QString& s) {
        for (const QChar c : s) QTest::sendKeyEvent(QTest::Click, window, Qt::Key(c.toUpper().unicode()), QString(c), c.isUpper() ? Qt::ShiftModifier : Qt::NoModifier);
        QCoreApplication::processEvents();
    }
    bool openBoard(const BoardSnapshot& s, const AssetMap& a = {}) {
        BoardSnapshot b = s;                                // objects in the order given
        QByteArray z;
        for (auto& o : b.objects) if (o->z.isEmpty()) { Object c = *o; c.z = z = Document::zBetween(z, {}); o = makeObject(std::move(c)); }
        const auto id = library->add(b, a);
        return id && openFirst();
    }
    bool openFirst() {                                        // a click before the card has its place would miss it
        if (!QTest::qWaitFor([&] { auto* i = find(QStringLiteral("card")); return i && i->width() > 0 && i->height() > 0; }, 2000)) return false;
        settle(60);
        return click(QStringLiteral("card")) && QTest::qWaitFor([&] { return session() != nullptr; }, 3000) && (settle(), true);
    }
    QImage grab() { settle(60); return window->grabWindow(); }
};
inline BoardSnapshot emptyBoard(const QString& title = QStringLiteral("Test")) { BoardSnapshot s; s.title = title; return s; }
}  // namespace wbtest
#define NO_WARNINGS QVERIFY2(wbtest::g_warnings.isEmpty(), qPrintable(wbtest::g_warnings.join(u'\n')))
