// Stand-in: everything stays in memory.
#include "Services.h"
#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QMutex>
#include <algorithm>

namespace wb {
namespace {

class Assets final : public IAssetStore {
public:
    AssetHash put(const QByteArray& data, const QString& mime) override {
        const AssetHash h = QCryptographicHash::hash(data, QCryptographicHash::Sha256);
        const QMutexLocker lock(&m_mutex);
        if (!m_map.contains(h)) m_map.insert(h, {data, mime});
        return h;
    }
    QByteArray get(const AssetHash& h) const override { const QMutexLocker l(&m_mutex); return m_map.value(h).first; }
    QString mime(const AssetHash& h) const override { const QMutexLocker l(&m_mutex); return m_map.value(h).second; }
    AssetMap all() const { const QMutexLocker l(&m_mutex); return m_map; }
private:
    mutable QMutex m_mutex;
    AssetMap m_map;
};

struct Board {
    BoardSnapshot snapshot;
    AssetMap assets;
    QByteArray thumbnail;
    bool removed = false;
    std::weak_ptr<IBoardSession> open;
};

class Session final : public IBoardSession {
public:
    explicit Session(std::shared_ptr<Board> b) : m_board(std::move(b)) {
        m_document.load(m_board->snapshot);
        for (auto it = m_board->assets.cbegin(); it != m_board->assets.cend(); ++it) m_assets.put(it->first, it->second);
        connect(&m_document, &Document::changed, this, [this] { m_board->snapshot.modified = QDateTime::currentMSecsSinceEpoch(); store(); });
    }
    ~Session() override { store(); }
    QUuid boardId() const override { return m_board->snapshot.boardId; }
    bool readOnly() const override { return false; }
    Document& document() override { return m_document; }
    IAssetStore& assets() override { return m_assets; }
    QString title() const override { return m_board->snapshot.title; }
    QVector<PenProfile> pens() const override { return m_board->snapshot.pens; }
    void setPens(QVector<PenProfile> p) override {
        if (p.isEmpty() || p.size() > MaxPens || p == m_board->snapshot.pens) return;
        m_board->snapshot.pens = std::move(p);
        emit pensChanged();
    }
    Viewport viewport() const override { return m_board->snapshot.view; }
    void setViewport(Viewport v) override { m_board->snapshot.view = v; }
    void setThumbnail(const QImage& i) override { QBuffer b(&m_board->thumbnail); b.open(QIODevice::WriteOnly); i.save(&b, "PNG"); }
    BoardSnapshot snapshot() const override {
        BoardSnapshot s = m_document.snapshot();
        s.title = title(); s.pens = pens(); s.view = viewport(); s.modified = m_board->snapshot.modified;
        return s;
    }
    SaveState saveState() const override { return SaveState::Saved; }
    QString saveError() const override { return {}; }
    bool saveCopyTo(const QString&) override { return false; }
    bool flush(int) override { store(); return true; }
private:
    void store() {
        m_board->snapshot = snapshot();
        m_board->assets = m_assets.all();
    }
    std::shared_ptr<Board> m_board;
    Document m_document;
    Assets m_assets;
};

class Library final : public IBoardLibrary {
public:
    explicit Library(ISettings& s) : m_settings(s) {}
    QString folder() const override { return m_folder; }
    QVector<BoardInfo> boards() const override {
        QVector<BoardInfo> out;
        for (const auto& b : m_boards)
            if (!b->removed) out << BoardInfo{b->snapshot.boardId, b->snapshot.title, {}, b->snapshot.modified, b->thumbnail, false};
        std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.modified > b.modified; });
        return out;
    }
    Result<QUuid> create(const QString& title, const BoardStyle& style, const QVector<PenProfile>& pens) override {
        BoardSnapshot s;
        s.boardId = newId(); s.title = title; s.style = style; s.pens = pens;
        s.created = s.modified = QDateTime::currentMSecsSinceEpoch();
        return insert(s, {});
    }
    Result<QUuid> add(const BoardSnapshot& in, const AssetMap& assets, const QByteArray& thumbnail = {}) override {
        BoardSnapshot s = in;
        if (s.boardId.isNull() || m_boards.contains(s.boardId)) s.boardId = newId();
        if (s.pens.isEmpty())
            for (const PenPreset& p : m_settings.penPresets()) if (p.id == m_settings.defaultPenPreset()) s.pens = p.pens;
        return insert(s, assets, thumbnail);
    }
    Result<QUuid> replace(QUuid existingId, const BoardSnapshot& in, const AssetMap& assets, const QByteArray& thumbnail = {}) override {
        const auto b = m_boards.value(existingId);
        if (existingId.isNull() || !b || b->removed) return {{}, tr("This board no longer exists.")};
        if (!b->open.expired()) return {{}, tr("This board is open. Close it first.")};
        BoardSnapshot s = in;
        s.boardId = existingId;
        if (s.pens.isEmpty())
            for (const PenPreset& p : m_settings.penPresets()) if (p.id == m_settings.defaultPenPreset()) s.pens = p.pens;
        if (s.modified <= 0) s.modified = QDateTime::currentMSecsSinceEpoch();
        b->snapshot = s;
        b->assets = assets;
        b->thumbnail = thumbnail;
        emit changed();
        return {existingId, {}};
    }
    OpenResult open(QUuid id) override {
        const auto b = m_boards.value(id);
        if (!b || b->removed) return {nullptr, OpenProblem::Missing, tr("This board no longer exists.")};
        if (!b->open.expired()) return {nullptr, OpenProblem::InUse, tr("This board is already open.")};
        std::shared_ptr<IBoardSession> s = std::make_shared<Session>(b);
        b->open = s;
        return {s, OpenProblem::None, {}};
    }
    Result<QUuid> openFile(const QString&) override { return {{}, tr("This file is not a board.")}; }
    bool rename(QUuid id, const QString& t) override {
        const auto b = m_boards.value(id);
        if (!b || t.trimmed().isEmpty()) return false;
        b->snapshot.title = t.trimmed();
        if (const auto s = b->open.lock()) emit s->titleChanged();
        emit changed();
        return true;
    }
    void remove(QUuid id) override { if (const auto b = m_boards.value(id)) { b->removed = true; emit changed(); } }
    void undoRemove(QUuid id) override { if (const auto b = m_boards.value(id)) { b->removed = false; emit changed(); } }
    void setFolder(const QString& f, bool) override { m_folder = f; emit changed(); }
    std::optional<qint64> newestBackup(QUuid) const override { return {}; }
    Result<QUuid> restoreBackup(QUuid) override { return {{}, tr("There is no backup.")}; }
    void shutdown() override {}
private:
    Result<QUuid> insert(const BoardSnapshot& s, const AssetMap& a, const QByteArray& thumbnail = {}) {
        auto b = std::make_shared<Board>();
        b->snapshot = s; b->assets = a; b->thumbnail = thumbnail;
        m_boards.insert(s.boardId, b);
        emit changed();
        return {s.boardId, {}};
    }
    ISettings& m_settings;
    QHash<QUuid, std::shared_ptr<Board>> m_boards;
    QString m_folder = QStringLiteral("memory");
};

class Settings final : public ISettings {
public:
    Settings() {
        m_backgrounds = {{newId(), tr("Default"), {}}};
        m_penPresets = {{newId(), tr("Default"), {{newId(), tr("Pen"), Texture::Pen, 3, 0xff1f1f1f},
                                                  {newId(), tr("Pencil"), Texture::Pencil, 4, 0xff6b6b6b},
                                                  {newId(), tr("Highlighter"), Texture::Highlighter, 20, 0xffffe600}}}};
        m_defaultBackground = m_backgrounds.first().id;
        m_defaultPenPreset = m_penPresets.first().id;
    }
#define WB_VALUE(Type, name, Name, initial) \
    Type name() const override { return m_##name; } \
    void set##Name(Type v) override { if (v == m_##name) return; m_##name = v; emit changed(QStringLiteral(#name)); } \
    Type m_##name = initial;
    WB_VALUE(QString, storageFolder, StorageFolder, {})
    WB_VALUE(TextRun, textFormat, TextFormat, {})
    WB_VALUE(TextRun, noteFormat, NoteFormat, {})
    WB_VALUE(QString, windowPlace, WindowPlace, {})
    WB_VALUE(ToolId, mouseTool, MouseTool, ToolId::Select)
    WB_VALUE(ToolId, tabletTool, TabletTool, ToolId::Draw)
    WB_VALUE(bool, scribbleToErase, ScribbleToErase, true)
    WB_VALUE(ScribbleSensitivity, scribbleSensitivity, ScribbleSensitivity, wb::ScribbleSensitivity::Normal)
    WB_VALUE(ThemeMode, theme, Theme, ThemeMode::System)
    WB_VALUE(bool, startupAnimation, StartupAnimation, true)
    WB_VALUE(bool, exportPattern, ExportPattern, false)
    WB_VALUE(ThicknessPolicy, thicknessPolicy, ThicknessPolicy, wb::ThicknessPolicy::HandwritingOnly)
    WB_VALUE(EraseMode, eraseMode, EraseMode, wb::EraseMode::Normal)
    WB_VALUE(bool, adaptiveEraser, AdaptiveEraser, true)
    WB_VALUE(TabletInput, tabletInput, TabletInput, wb::TabletInput::Automatic)
    WB_VALUE(PenAction, penButton1, PenButton1, PenAction::Select)
    WB_VALUE(PenAction, penButton2, PenButton2, PenAction::Select)
    WB_VALUE(qint64, lastUpdateCheckMs, LastUpdateCheckMs, 0)
    WB_VALUE(QString, skippedUpdateVersion, SkippedUpdateVersion, {})
#undef WB_VALUE
    float eraserSizePx() const override { return m_eraser; }
    void setEraserSizePx(float v) override {
        v = std::clamp(v, 4.f, 200.f);
        if (v != m_eraser) { m_eraser = v; emit changed(QStringLiteral("eraserSizePx")); }
    }
    QVector<QRgb> recentColors() const override { return m_colors; }
    void setRecentColors(QVector<QRgb> v) override { m_colors = v.first(std::min<qsizetype>(8, v.size())); emit changed(QStringLiteral("recentColors")); }
    QStringList recentEmoji() const override { return m_emoji; }
    void setRecentEmoji(QStringList v) override { m_emoji = v.first(std::min<qsizetype>(24, v.size())); emit changed(QStringLiteral("recentEmoji")); }
    // As the real settings: a list without the default preset is ignored.
    QVector<BackgroundPreset> backgroundPresets() const override { return m_backgrounds; }
    void setBackgroundPresets(QVector<BackgroundPreset> v) override {
        if (!contains(v, m_defaultBackground)) return;
        m_backgrounds = v;
        emit changed(QStringLiteral("backgroundPresets"));
    }
    QUuid defaultBackgroundPreset() const override { return m_defaultBackground; }
    void setDefaultBackgroundPreset(QUuid id) override {
        if (id == m_defaultBackground || !contains(m_backgrounds, id)) return;
        m_defaultBackground = id;
        emit changed(QStringLiteral("defaultBackgroundPreset"));
    }
    QVector<PenPreset> penPresets() const override { return m_penPresets; }
    void setPenPresets(QVector<PenPreset> v) override {
        if (!contains(v, m_defaultPenPreset)) return;
        for (const auto& p : v) if (p.pens.isEmpty() || p.pens.size() > MaxPens) return;
        m_penPresets = v;
        emit changed(QStringLiteral("penPresets"));
    }
    QUuid defaultPenPreset() const override { return m_defaultPenPreset; }
    void setDefaultPenPreset(QUuid id) override {
        if (id == m_defaultPenPreset || !contains(m_penPresets, id)) return;
        m_defaultPenPreset = id;
        emit changed(QStringLiteral("defaultPenPreset"));
    }
private:
    template <class P> static bool contains(const QVector<P>& v, QUuid id) {
        return std::any_of(v.begin(), v.end(), [&](const P& p) { return p.id == id; });
    }
    float m_eraser = 24;
    QVector<QRgb> m_colors;
    QStringList m_emoji;
    QVector<BackgroundPreset> m_backgrounds;
    QVector<PenPreset> m_penPresets;
    QUuid m_defaultBackground, m_defaultPenPreset;
};

}  // namespace

void installStorage(Services& s) {
    s.settings = s.make<Settings>();
    s.library = s.make<Library>(*s.settings);
}
}  // namespace wb
