#include "BoardController.h"
#include "KeyMap.h"
#include "SettingsController.h"
#include "ShareCodec.h"
#include <QUrl>
#include <algorithm>
#include <numeric>

namespace wb {
namespace {
void xorHash(QByteArray& acc, const QByteArray& h) {
    if (acc.size() != 32 || h.size() != 32) return;
    for (qsizetype i = 0; i < 32; ++i) {
        acc[i] = char(acc[i] ^ h[i]);
    }
}
}  // namespace
BoardController::BoardController(Services& s, WindowEvents& e) : m_services(s), m_events(e) {
    m_savingDelay.setSingleShot(true);
    m_savingDelay.setInterval(600);        // saving usually takes a moment only; a flickering text would disturb
    connect(&m_savingDelay, &QTimer::timeout, this, [this] {
        if (m_session && m_session->saveState() == SaveState::Saving) { m_saveText = QStringLiteral("saving"); emit saveStateChanged(); }
    });
    m_pens.save = [this](const QVector<PenProfile>& v) { if (m_session) m_session->setPens(v); updatePens(); };
    connect(&m_selection, &Selection::changed, this, &BoardController::updateSelection);
    connect(s.router, &IPointerRouter::toolChanged, this, &BoardController::toolChanged);
    connect(s.router, &IPointerRouter::tabletSeenChanged, this, &BoardController::toolChanged);
    connect(s.textEditing, &ITextEditing::changed, this, &BoardController::formatChanged);
    connect(s.import, &IContentImport::pdfNeedsChoice, this, &BoardController::pdfNeedsChoice);
    if (s.cloud) {
        connect(s.cloud, &ICloudService::authChanged, this, &BoardController::refreshShareLinks);
        connect(s.cloud, &ICloudService::linksChanged, this, [this](QUuid id) {
            if (m_session && !m_isCloudPreview && m_session->boardId() == id) {
                m_cleanHash = m_contentHash;
                refreshShareLinks();
            }
        });
    }
    connect(this, &BoardController::liveOverlaysChanged, this, &BoardController::liveCursorsChanged);
    connect(this, &BoardController::liveChanged, this, &BoardController::liveBannedChanged);
    e.keys = [this](QKeyEvent& k) { return key(k); };
}
BoardController::~BoardController() { m_events.keys = nullptr; end(); }

// ---- life

void BoardController::setCanvas(QQuickItem* item) {
    end();
    if (m_canvas) disconnect(m_canvas->item(), nullptr, this, nullptr);
    m_canvas = item ? dynamic_cast<ICanvas*>(item) : nullptr;
    if (item && !m_canvas) { qWarning("WhiteboardCanvas is not an ICanvas"); return; }
    if (item) connect(item, SIGNAL(viewChanged()), this, SLOT(onView()));
}

void BoardController::begin(std::shared_ptr<IBoardSession> s) {
    beginSession(std::move(s), false, {});
}

void BoardController::beginPreview(std::shared_ptr<IBoardSession> s, const SharedBoard& meta) {
    beginSession(std::move(s), true, meta);
}

void BoardController::beginLive(std::shared_ptr<ILiveSession> liveSession) {
    if (!liveSession) return;
    if (liveSession->pens().isEmpty() && m_services.settings) {
        const auto presets = m_services.settings->penPresets();
        const QUuid defId = m_services.settings->defaultPenPreset();
        for (const auto& p : presets) {
            if (p.id == defId && !p.pens.isEmpty()) {
                liveSession->setPens(p.pens);
                break;
            }
        }
        if (liveSession->pens().isEmpty() && !presets.isEmpty()) {
            liveSession->setPens(presets.first().pens);
        }
    }
    beginSession(std::move(liveSession), false, {});
}

void BoardController::beginSession(std::shared_ptr<IBoardSession> s, bool isPreview, const SharedBoard& previewMeta) {
    end();
    if (!m_canvas || !s) return;
    m_session = std::move(s);
    m_isCloudPreview = isPreview;
    m_previewBoard = isPreview ? previewMeta : SharedBoard{};
    m_live = dynamic_cast<ILiveSession*>(m_session.get());
    m_liveCopying = false;
    m_lastReadOnly = readOnly();
    const bool isLocal = !m_isCloudPreview && !m_live;
    m_objectsXor.fill('\0', 32);
    m_contentHash.clear();
    m_cleanHash.clear();
    Document& doc = m_session->document();
    if (isLocal) {
        for (const auto& obj : doc.inOrder()) {
            if (obj) xorHash(m_objectsXor, objectContentHash(*obj));
        }
        recomputeContentHash();
        if (m_services.cloud && m_services.cloud->signedIn()) {
            const auto links = m_services.cloud->linksForBoard(m_session->boardId());
            if (!links.isEmpty()) {
                const qint64 modified = m_session->snapshot().modified;
                const bool anyOutdated = std::any_of(links.begin(), links.end(), [&](const BoardShareLink& l) {
                    return l.isOutdated(modified, m_session->title());
                });
                if (!anyOutdated) m_cleanHash = m_contentHash;
            }
        }
    }
    m_pens.load(m_session->pens());
    m_context.reset(new ToolContext{*m_session, *m_canvas, m_selection, *m_services.settings, m_services, m_session->pens().value(0), {}});
    m_penId = m_penOfBoard.value(m_session->boardId());
    m_lastInk = m_lastHighlighter = {};
    updatePens();
    connect(&doc, &Document::historyChanged, this, &BoardController::historyChanged);
    connect(&doc, &Document::changed, this, [this](const Command& c) {
        m_thumbnailOld = true;
        if (!m_isCloudPreview && !m_live) {
            for (const Change& ch : c.changes) {
                if (ch.before) xorHash(m_objectsXor, objectContentHash(*ch.before));
                if (ch.after) xorHash(m_objectsXor, objectContentHash(*ch.after));
            }
            recomputeContentHash();
            refreshShareLinks();
        }
        if (c.style) emit styleChanged();
        if (m_live) emit liveOverlaysChanged();
        emit historyChanged();             // isEmpty
    });
    connect(m_session.get(), &IBoardSession::titleChanged, this, [this] {
        if (!m_isCloudPreview && !m_live) {
            recomputeContentHash();
            refreshShareLinks();
        }
        emit titleChanged();
    });
    connect(m_session.get(), &IBoardSession::saveStateChanged, this, &BoardController::updateSave);
    connect(m_session.get(), &IBoardSession::pensChanged, this, [this] { m_pens.load(m_session->pens()); updatePens(); });
    if (m_live) {
        connect(m_live, &ILiveSession::roomInfoChanged, this, [this] {
            const bool nowRo = readOnly();
            if (nowRo != m_lastReadOnly) {
                m_lastReadOnly = nowRo;
                if (nowRo) {
                    m_services.router->cancelGesture();
                    if (m_services.textEditing->active()) m_services.textEditing->commit();
                    m_selection.clear();
                    for (const Device d : {Device::Mouse, Device::Pen}) m_services.router->setTool(d, ToolId::Pan);
                } else {
                    m_services.router->setTool(Device::Mouse, m_services.settings->mouseTool());
                    m_services.router->setTool(Device::Pen, m_services.settings->tabletTool());
                }
                emit openChanged();
                emit toolChanged();
            }
            emit liveChanged();
            emit livePeersChanged();       // who can edit
            emit historyChanged();
        });
        connect(m_live, &ILiveSession::connectionStateChanged, this, &BoardController::liveChanged);
        connect(m_live, &ILiveSession::peersChanged, this, [this] {
            emit livePeersChanged();
            emit liveOverlaysChanged();
        });
        connect(m_live, &ILiveSession::cursorsChanged, this, &BoardController::liveCursorsChanged);
        connect(m_live, &ILiveSession::bannedUsersChanged, this, &BoardController::liveBannedChanged);
        connect(m_live, &ILiveSession::locksChanged, this, &BoardController::liveOverlaysChanged);
        connect(m_live, &ILiveSession::liveHistoryChanged, this, &BoardController::historyChanged);
        connect(m_live, &ILiveSession::notice, this, &BoardController::liveNotice);
        connect(m_live, &ILiveSession::kicked, this, [this](const QString& reason) {
            emit liveExited(reason.isEmpty() ? tr("You were removed from the live room.") : reason);
        });
        connect(m_live, &ILiveSession::replacedByOtherDevice, this, [this] {
            emit liveExited(tr("This live room was opened on another device."));
        });
    }
    m_thumbnailOld = isLocal && doc.count() == 0;     // a new board has none yet

    m_canvas->setSession(m_session.get());
    m_services.edit->setContext(m_context.get());
    m_services.textEditing->setContext(m_context.get());
    m_services.import->setContext(m_context.get());
    // After "edit", which removes deleted objects from the selection first.
    connect(&doc, &Document::changed, this, &BoardController::updateSelection);
    if (QQuickWindow* w = m_canvas->item()->window()) {
        m_services.router->attach(w, m_context.get());
        m_events.attach(w);                // asked before the router
    }
    if (readOnly()) for (const Device d : {Device::Mouse, Device::Pen}) m_services.router->setTool(d, ToolId::Pan);
    updateSave();
    updateSelection();
    refreshShareLinks();
    emit openChanged(); emit previewBoardChanged(); emit liveChanged(); emit livePeersChanged(); emit liveOverlaysChanged();
    emit titleChanged(); emit historyChanged(); emit toolChanged(); emit styleChanged(); emit viewChanged();
}

QVariantMap BoardController::previewBoard() const {
    if (!m_session || !m_isCloudPreview) return {};
    return {
        {QStringLiteral("id"), m_previewBoard.id},
        {QStringLiteral("groupId"), m_previewBoard.groupId},
        {QStringLiteral("ownerName"), m_previewBoard.ownerName},
        {QStringLiteral("ownerAvatarUrl"), m_previewBoard.ownerAvatarUrl.toString()},
        {QStringLiteral("title"), m_previewBoard.title},
        {QStringLiteral("version"), m_previewBoard.version},
        {QStringLiteral("likeCount"), m_previewBoard.likeCount},
        {QStringLiteral("likedByMe"), m_previewBoard.likedByMe}
    };
}

void BoardController::updatePreviewLike(const QString& gid, const QString& bid, bool liked, int likeCount) {
    if (!m_session || !m_isCloudPreview) return;
    if (m_previewBoard.groupId != gid || m_previewBoard.id != bid) return;
    if (m_previewBoard.likedByMe == liked && m_previewBoard.likeCount == likeCount) return;
    m_previewBoard.likedByMe = liked;
    m_previewBoard.likeCount = likeCount;
    emit previewBoardChanged();
}

void BoardController::recomputeContentHash() {
    if (!m_session || m_isCloudPreview) {
        m_contentHash.clear();
        return;
    }
    m_contentHash = boardContentHash(m_session->title(), m_session->document().style(), m_objectsXor);
}

void BoardController::refreshShareLinks() {
    QVariantList links;
    bool unpushed = false;
    if (m_session && !m_isCloudPreview && m_services.cloud && m_services.cloud->signedIn()) {
        const QUuid bid = m_session->boardId();
        const qint64 modified = m_session->snapshot().modified;
        for (const BoardShareLink& l : m_services.cloud->linksForBoard(bid)) {
            const bool dirty = !l.uploadedHash.isEmpty()
                ? l.isOutdated(modified, m_session->title(), m_contentHash)
                : (!m_cleanHash.isEmpty() ? (m_contentHash != m_cleanHash) : l.isOutdated(modified, m_session->title()));
            unpushed |= dirty;
            links.append(QVariantMap{
                {QStringLiteral("groupId"), l.groupId},
                {QStringLiteral("groupName"), l.groupName},
                {QStringLiteral("sharedBoardId"), l.sharedBoardId},
                {QStringLiteral("version"), l.version},
                {QStringLiteral("uploadedModified"), l.uploadedModified},
                {QStringLiteral("hasLocalChanges"), dirty}
            });
        }
    }
    if (links != m_shareLinks || unpushed != m_hasUnpushedChanges) {
        m_shareLinks = std::move(links);
        m_hasUnpushedChanges = unpushed;
        emit shareLinksChanged();
    }
}

bool BoardController::finishAndFlush() {
    if (!m_session) return true;
    m_services.router->cancelGesture();
    m_services.textEditing->commit();
    // While saving fails, a long wait would only freeze the window.
    return m_session->flush(m_session->saveState() == SaveState::Failing ? 1500 : 10000);
}

void BoardController::takeThumbnail(std::function<void()> done) {
    if (!m_session || !m_thumbnailOld || readOnly()) { done(); return; }
    m_thumbnailOld = false;
    m_selection.clear();
    auto once = std::make_shared<std::function<void()>>(std::move(done));
    const auto finish = [once] { if (*once) { const auto f = std::exchange(*once, nullptr); f(); } };
    QTimer::singleShot(500, this, finish);
    m_canvas->requestThumbnail({480, 300}, [this, finish, weak = std::weak_ptr(m_session)](const QImage& i) {
        if (const auto s = weak.lock(); s && !i.isNull()) s->setThumbnail(i);
        finish();
    });
}

void BoardController::drawThumbnail(std::function<void(QImage)> done) {
    auto once = std::make_shared<std::function<void(QImage)>>(std::move(done));
    const auto finish = [once](const QImage& i) { if (*once) { const auto f = std::exchange(*once, nullptr); f(i); } };
    const bool possible = m_session && m_canvas;
    QTimer::singleShot(possible ? 10000 : 0, this, [finish] { finish({}); });
    if (!possible) return;
    // The canvas does not answer for a board that has been closed.
    connect(this, &BoardController::openChanged, this, [finish] { finish({}); }, Qt::ConnectionType(Qt::QueuedConnection | Qt::SingleShotConnection));
    m_canvas->requestThumbnail({480, 300}, finish);
}

void BoardController::finishText() { if (m_session) m_services.textEditing->commit(); }

void BoardController::end() {
    if (!m_session) return;
    m_services.textEditing->setContext(nullptr);
    m_services.router->attach(nullptr, nullptr);
    m_services.import->setContext(nullptr);
    m_services.edit->setContext(nullptr);
    m_selection.clear();
    m_canvas->setSession(nullptr);
    if (m_services.exporter->busy()) m_services.exporter->cancel();
    m_services.content->release(m_session->assets());
    m_context.reset();
    if (!m_isCloudPreview && !m_live) {
        m_penOfBoard.insert(m_session->boardId(), m_penId);
    }
    disconnect(m_session.get(), nullptr, this, nullptr);
    disconnect(&m_session->document(), nullptr, this, nullptr);
    if (m_live) {
        m_live->leaveRoom();
    } else if (!m_isCloudPreview) {
        m_session->flush(m_session->saveState() == SaveState::Failing ? 0 : 10000);
    }
    m_session.reset();
    m_isCloudPreview = false;
    m_previewBoard = {};
    m_live = nullptr;
    m_liveCopying = false;
    m_lastReadOnly = false;
    m_shareLinks.clear();
    m_hasUnpushedChanges = false;
    m_objectsXor.clear();
    m_contentHash.clear();
    m_cleanHash.clear();
    m_savingDelay.stop();
    m_saveText = QStringLiteral("saved");
    m_penChord.invalidate();
    emit openChanged(); emit previewBoardChanged(); emit liveChanged(); emit livePeersChanged(); emit liveOverlaysChanged();
    emit shareLinksChanged(); emit titleChanged(); emit historyChanged(); emit saveStateChanged(); emit selectionChanged();
}

void BoardController::updateSave() {
    if (!m_session) return;
    switch (m_session->saveState()) {
    case SaveState::Saving: if (m_saveText == u"saved" && !m_savingDelay.isActive()) m_savingDelay.start(); return;
    case SaveState::Saved: m_saveText = QStringLiteral("saved"); break;
    case SaveState::Failing: m_saveText = QStringLiteral("failing"); break;
    }
    m_savingDelay.stop();
    emit saveStateChanged();
}

// ---- pens and tools

void BoardController::updatePens() {
    const auto& v = m_pens.pens();
    if (v.isEmpty()) return;
    const auto it = std::find_if(v.begin(), v.end(), [&](const PenProfile& p) { return p.id == m_penId; });
    m_pen = it != v.end() ? int(it - v.begin()) : std::clamp(m_pen, 0, int(v.size()) - 1);
    applyPen();
}
void BoardController::applyPen() {
    const PenProfile& p = m_pens.pens()[m_pen];
    m_penId = p.id;
    (p.texture == Texture::Highlighter ? m_lastHighlighter : m_lastInk) = p.id;
    if (m_context) m_context->pen = p;
    emit penChanged();
}
QString BoardController::mouseTool() const { return toolName(m_services.router->tool(Device::Mouse)); }
QString BoardController::penTool() const { return toolName(m_services.router->tool(Device::Pen)); }
QString BoardController::clickTool() const { return toolName(m_services.router->tool(m_services.router->lastUiDevice())); }

Device BoardController::keyboardDevice() const {
    return m_events.lastDevice() == Device::Pen ? Device::Pen : Device::Mouse;
}

void BoardController::setTool(Device d, ToolId t, const QVariantMap& options) {
    if (!m_session || readOnly()) return;
    if (m_services.textEditing->active()) m_services.textEditing->commit();
    m_services.router->setTool(d, t, options);
    const bool selecting = m_services.router->tool(Device::Mouse) == ToolId::Select ||
                           (tabletSeen() && m_services.router->tool(Device::Pen) == ToolId::Select);
    if (!selecting) m_selection.clear();
}
void BoardController::useTool(const QString& name, const QVariantMap& options) {
    setTool(m_services.router->lastUiDevice(), toolId(name), options);
}
std::pair<ToolId, QVariantMap> BoardController::shapeTool() const {
    const std::pair style(QStringLiteral("style"), QVariant(int(m_lineStyle)));
    if (m_shape == u"arrow" || m_shape == u"doubleArrow") return {ToolId::Arrow, {{QStringLiteral("double"), m_shape == u"doubleArrow"}, style}};
    return {ToolId::Shape, {{QStringLiteral("shape"), m_shape}, style}};
}
void BoardController::useShape(const QString& kind) {
    m_shape = kind;
    const auto [tool, options] = shapeTool();
    setTool(m_services.router->lastUiDevice(), tool, options);
    emit toolChanged();
}
void BoardController::useLineStyle(int style) {
    m_lineStyle = LineStyle(std::clamp(style, 0, 2));
    // Whoever is about to draw a shape draws it with this line.
    const auto [tool, options] = shapeTool();
    for (const Device d : {Device::Mouse, Device::Pen}) if (m_services.router->tool(d) == tool) setTool(d, tool, options);
    emit toolChanged();
}
void BoardController::setLineStyle(int style) {
    if (m_session && !readOnly()) m_services.edit->setLineStyle(LineStyle(std::clamp(style, 0, 2)));
}
void BoardController::useNote(const QColor& c) {
    m_noteFill = c.rgb() | 0xff000000;
    setTool(m_services.router->lastUiDevice(), ToolId::Note, {{QStringLiteral("fill"), uint(m_noteFill)}});
    emit toolChanged();
}
void BoardController::usePen(int i) {
    if (i < 0 || i >= m_pens.count() || readOnly()) return;
    m_pen = i;
    applyPen();
    setTool(m_services.router->lastUiDevice(), ToolId::Draw, {});
}

// ---- view

void BoardController::onView() {
    emit viewChanged();
    if (m_live) emit liveOverlaysChanged();
}
void BoardController::zoomBy(double f) {
    if (m_canvas) m_canvas->zoomAt({m_canvas->item()->width() / 2, m_canvas->item()->height() / 2}, f);
}
void BoardController::resetZoom() { if (m_canvas) m_canvas->setView({m_canvas->view().center, 1}, true); }
void BoardController::fit() { if (m_canvas) m_canvas->fitContent(true); }

// ---- document

void BoardController::rename(const QString& t) {
    if (!m_session || readOnly() || t.trimmed().isEmpty() || t.trimmed() == title()) return;
    if (m_live) m_live->setRoomTitle(t.trimmed());
    else m_services.library->rename(m_session->boardId(), t.trimmed());
}
QVariantMap BoardController::style() const {
    const BoardStyle s = m_session ? m_session->document().style() : BoardStyle();
    return {{QStringLiteral("background"), QColor(s.background)}, {QStringLiteral("pattern"), int(s.pattern)}, {QStringLiteral("spacing"), s.spacing},
            {QStringLiteral("opacity"), patternOpacity(s)}};
}
void BoardController::setStyle(const QVariantMap& v) {
    if (m_session) setStyle(SettingsController::withStyle(m_session->document().style(), v));
}
void BoardController::setStyle(const BoardStyle& after) {
    if (!m_session || readOnly()) return;
    const BoardStyle before = m_session->document().style();
    if (before != after) m_session->document().apply({tr("Background"), {}, std::pair(before, after), {}});
}
void BoardController::recolor(const QColor& c) {
    if (!m_session || readOnly() || !c.isValid()) return;
    if (textActive()) m_services.textEditing->applyFormat({{QStringLiteral("color"), uint(c.rgb() | 0xff000000)}});
    else m_services.edit->recolor(c.rgb() | 0xff000000);
}
void BoardController::setNoteFill(const QColor& c) {
    if (!m_session || readOnly() || !c.isValid()) return;
    if (textActive()) m_services.textEditing->commit();
    m_services.edit->setNoteFill(c.rgb() | 0xff000000);
}
void BoardController::applyFormat(const QVariantMap& v) {
    if (m_session && !readOnly()) m_services.textEditing->applyFormat(v);
}
QVariantMap BoardController::format() const {
    if (!m_session) return {};
    const TextRun r = m_services.textEditing->currentFormat();
    // Empty family, size 0 and color 0 mean that the selected characters differ.
    return {{QStringLiteral("family"), r.family}, {QStringLiteral("size"), r.size},
            {QStringLiteral("bold"), r.bold}, {QStringLiteral("italic"), r.italic}, {QStringLiteral("underline"), r.underline},
            {QStringLiteral("color"), QColor(r.color)}, {QStringLiteral("mixedColor"), r.color == 0}};
}
void BoardController::insertFiles(const QList<QUrl>& v) {
    if (m_canvas) insertFilesAt(v, {m_canvas->item()->width() / 2, m_canvas->item()->height() / 2});
}
void BoardController::insertFilesAt(const QList<QUrl>& urls, QPointF pos) {
    if (!m_session || readOnly()) return;
    QStringList files;
    for (const QUrl& u : urls) if (u.isLocalFile()) files << u.toLocalFile();
    if (!files.isEmpty()) m_services.import->addFiles(files, m_canvas->toBoard(pos));
}
void BoardController::importWholePdf(const QString& path, int pages) {
    if (!m_session || readOnly()) return;
    QVector<int> all(pages);
    std::iota(all.begin(), all.end(), 0);
    m_services.import->addPdf(path, all, {}, m_canvas->view().center);
}

// ---- selection

void BoardController::updateSelection() {
    if (!m_session) return;
    QVariantMap info;
    m_selectionBounds = {};
    int count = 0;
    bool text = false, note = false, ink = false, rotated = false;
    int lineStyle = -2;                    // -2: no shapes, -1: several styles
    QColor color, fill;
    for (const ObjectId& id : m_selection.ids()) {
        const ObjectPtr o = m_session->document().object(id);
        if (!o) continue;
        ++count;
        const QRectF r = worldBounds(*o);
        m_selectionBounds = m_selectionBounds.isNull() ? r : m_selectionBounds.united(r);
        rotated |= o->rotation != 0;
        if (const auto* s = o->as<ShapeData>()) lineStyle = lineStyle == -2 || lineStyle == int(s->style) ? int(s->style) : -1;
        std::visit([&](const auto& d) {
            if constexpr (requires { d.runs; }) {
                text = true;
                if (!d.runs.isEmpty()) color = QColor(d.runs.first().color);
            } else if constexpr (requires { d.color; }) { ink = true; color = QColor(d.color); }
            if constexpr (requires { d.fill; }) { note = true; fill = QColor(d.fill); }
        }, o->data);
    }
    if (count) info = {{QStringLiteral("count"), count}, {QStringLiteral("text"), text}, {QStringLiteral("note"), note},
                       {QStringLiteral("ink"), ink}, {QStringLiteral("rotated"), rotated},
                       {QStringLiteral("shape"), lineStyle != -2}, {QStringLiteral("lineStyle"), lineStyle},
                       {QStringLiteral("color"), color.isValid() ? color : QColor(Qt::black)},
                       {QStringLiteral("fill"), fill.isValid() ? fill : QColor(Qt::white)}};
    m_selectionInfo = info;
    emit selectionChanged();
    emit viewChanged();
    emit formatChanged();
}
QRectF BoardController::selectionRect() const {
    if (!m_canvas || !m_session || m_selectionInfo.isEmpty()) return {};
    return QRectF(m_canvas->toScreen(m_selectionBounds.topLeft()), m_canvas->toScreen(m_selectionBounds.bottomRight()));
}

// ---- keyboard

bool BoardController::key(QKeyEvent& e) {
    // The second part: a dialog of another module, e.g. the PDF import.
    if (!m_session || m_events.dialogOpen() || (m_events.focusInPopup() && !m_events.popupOpen())) return false;
    if (e.key() == Qt::Key_Alt || e.key() == Qt::Key_Control || e.key() == Qt::Key_Shift || e.key() == Qt::Key_AltGr) return false;
    const bool chord = m_penChord.isValid() && m_penChord.elapsed() < 3000;
    m_penChord.invalidate();
    // Esc first stops a gesture. Only when there was none does it do anything else.
    if (e.key() == Qt::Key_Escape && m_services.router->cancelGesture()) return true;
    if (e.key() == Qt::Key_Escape && m_events.popupOpen()) { emit m_events.closePopups(); return true; }

    const ShortcutDef* s = findShortcut(e);
    if (textActive()) {                    // only formatting and Esc; everything else belongs to the text
        if (e.key() == Qt::Key_Escape) { m_services.textEditing->commit(); return true; }
        if (m_events.focusInPopup() && m_events.typing()) return false;
        const QByteArray id = s ? s->id : "";
        if (id != "bold" && id != "italic" && id != "underline") return false;
        if (!e.isAutoRepeat()) run(id, Device::Mouse);
        return true;
    }
    if (m_events.typing()) return false;
    if (chord && !(e.modifiers() & ~(Qt::AltModifier | Qt::KeypadModifier))) {
        const int k = normalKey(e).key();
        if (k >= Qt::Key_0 && k <= Qt::Key_9) {
            const int i = k == Qt::Key_0 ? 9 : k - Qt::Key_1;
            if (i < m_pens.count() && !readOnly()) { m_pen = i; applyPen(); setTool(keyboardDevice(), ToolId::Draw, {}); }
            return true;
        }
    }
    if (s) {
        std::optional<QPointF> at = m_events.canvasPointer();
        if (at) at = m_canvas->toBoard(m_canvas->item()->mapFromScene(*at));
        if (s->repeats || !e.isAutoRepeat()) run(s->id, keyboardDevice(), at);
        return true;
    }
    return !m_events.focusInPopup() && plainKey(e);
}

void BoardController::run(const QString& id) { run(id.toLatin1(), m_services.router->lastUiDevice()); }

void BoardController::run(const QByteArray& id, Device device, std::optional<QPointF> pointer) {
    if (!m_session) return;
    IEditActions& edit = *m_services.edit;
    if (id == "zoomIn") { zoomBy(1.25); return; }
    if (id == "zoomOut") { zoomBy(0.8); return; }
    if (id == "zoom100") { resetZoom(); return; }
    if (id == "export") { emit m_events.closePopups(); emit exportRequested(); return; }
    if (id == "copy") { edit.copy(); return; }
    if (id == "selectAll") { edit.selectAll(); return; }
    if (readOnly()) return;
    if (id == "undo" || id == "redo") {
        if (m_services.router->cancelGesture()) return;
        if (m_services.textEditing->active()) m_services.textEditing->commit();
        if (m_live) {
            if (id == "undo") m_live->liveUndo(); else m_live->liveRedo();
        } else {
            if (id == "undo") m_session->document().undo(); else m_session->document().redo();
        }
        return;
    }
    if (id == "bold" || id == "italic" || id == "underline") {
        if (!textActive() && !m_selectionInfo.value(QStringLiteral("text")).toBool()) return;
        const QString k = QString::fromLatin1(id);
        applyFormat({{k, !format().value(k).toBool()}});
        return;
    }
    emit m_events.closePopups();
    if (textActive()) m_services.textEditing->commit();   // the actions below are about whole objects
    if (id == "cut") edit.cut();
    else if (id == "paste") edit.paste(pointer);
    else if (id == "duplicate") edit.duplicate();
    else if (id == "delete") edit.deleteSelected();
    else if (id == "toFront") edit.toFront();
    else if (id == "toBack") edit.toBack();
    else if (id == "rotateLeft") edit.rotateBy(-15);
    else if (id == "rotateRight") edit.rotateBy(15);
    else if (id == "select") setTool(device, ToolId::Select, {});
    else if (id == "eraser") setTool(device, ToolId::Erase, {});
    else if (id == "arrow" || id == "doubleArrow") {
        m_shape = QString::fromLatin1(id);
        const auto [tool, options] = shapeTool();
        setTool(device, tool, options);
        emit toolChanged();
    } else if (id == "pen" || id == "highlighter") {
        const bool wanted = id == "highlighter";
        const QUuid last = wanted ? m_lastHighlighter : m_lastInk;
        int found = -1;
        for (int i = m_pens.count() - 1; i >= 0; --i) {
            const PenProfile& p = m_pens.pens()[i];
            if ((p.texture == Texture::Highlighter) != wanted) continue;
            if (found < 0 || p.id == last || m_pens.pens()[found].id != last) found = i;
        }
        if (found >= 0) { m_pen = found; applyPen(); }
        if (found >= 0 || !wanted) setTool(device, ToolId::Draw, {});
        if (!wanted) m_penChord.start();
    }
}

bool BoardController::plainKey(const QKeyEvent& e) {
    const auto mods = e.modifiers() & ~Qt::KeypadModifier;
    const bool shift = mods == Qt::ShiftModifier, ctrl = mods == Qt::ControlModifier;
    if (mods && !shift && !ctrl) return false;
    if (e.key() == Qt::Key_Escape && !mods) {
        m_selection.clear();
        // Tools that place things cannot leave themselves: Esc returns to the device's usual tool.
        const auto placing = [](ToolId t) { return t == ToolId::Emoji || t == ToolId::Note || t == ToolId::Text || t == ToolId::Shape || t == ToolId::Arrow; };
        for (const Device d : {Device::Mouse, Device::Pen}) {
            if (!placing(m_services.router->tool(d))) continue;
            const ToolId usual = d == Device::Mouse ? m_services.settings->mouseTool() : m_services.settings->tabletTool();
            setTool(d, placing(usual) ? ToolId::Select : usual, {});
        }
        return true;
    }
    if (e.key() == Qt::Key_Delete && !mods) {
        if (!readOnly()) m_services.edit->deleteSelected();
        return true;
    }
    QPointF d;
    switch (e.key()) {
    case Qt::Key_Left: d = {-1, 0}; break;
    case Qt::Key_Right: d = {1, 0}; break;
    case Qt::Key_Up: d = {0, -1}; break;
    case Qt::Key_Down: d = {0, 1}; break;
    default: return false;
    }
    if (!m_selection.isEmpty() && !readOnly()) {
        if (shift) m_services.edit->resizeBy(d.x() > 0 || d.y() < 0 ? 1.05 : 1 / 1.05);
        else m_services.edit->nudge(d * (ctrl ? 10 : 1));
    } else if (shift) {
        zoomBy(d.x() > 0 || d.y() < 0 ? 1.1 : 1 / 1.1);
    } else if (m_canvas) {
        Viewport v = m_canvas->view();
        v.center += d * (80 / v.zoom);
        m_canvas->setView(v, false);
    }
    return true;
}

// ---- live collaboration

QString BoardController::liveStatus() const {
    if (!m_live) return QStringLiteral("disconnected");
    switch (m_live->connectionState()) {
    case LiveConnectionState::Connected: return QStringLiteral("connected");
    case LiveConnectionState::Connecting: return QStringLiteral("connecting");
    case LiveConnectionState::Reconnecting: return QStringLiteral("reconnecting");
    case LiveConnectionState::Ended: return QStringLiteral("ended");
    case LiveConnectionState::Disconnected: return QStringLiteral("disconnected");
    }
    return QStringLiteral("disconnected");
}

QVariantList BoardController::livePeers() const {
    if (!m_live) return {};
    const QString me = m_live->localUserId();
    QVariantList out;
    const auto peers = m_live->peers();
    out.reserve(peers.size());
    for (const auto& p : peers) {
        out.append(QVariantMap{
            {QStringLiteral("userId"), p.userId},
            {QStringLiteral("displayName"), p.displayName},
            {QStringLiteral("avatarUrl"), p.avatarUrl.toString()},
            {QStringLiteral("color"), QColor::fromRgb(p.color)},
            {QStringLiteral("isHost"), p.isHost},
            {QStringLiteral("isMe"), p.userId == me},
            {QStringLiteral("canEdit"), m_live->canEdit(p.userId)},
            {QStringLiteral("ownAccess"), !p.isHost && p.access != LiveAccess::Room}
        });
    }
    return out;
}

QVariantList BoardController::liveCursors() const {
    if (!m_live || !m_canvas) return {};
    QHash<QString, LivePeer> peerMap;
    for (const auto& p : m_live->peers()) peerMap.insert(p.userId, p);

    QVariantList out;
    const auto cursors = m_live->remoteCursors();
    out.reserve(cursors.size());
    for (const auto& c : cursors) {
        const auto pIt = peerMap.constFind(c.userId);
        if (pIt == peerMap.constEnd()) continue;
        const QPointF scr = m_canvas->toScreen(c.boardPos);
        out.append(QVariantMap{
            {QStringLiteral("userId"), c.userId},
            {QStringLiteral("displayName"), pIt->displayName},
            {QStringLiteral("color"), QColor::fromRgb(pIt->color)},
            {QStringLiteral("x"), scr.x()},
            {QStringLiteral("y"), scr.y()},
            {QStringLiteral("tool"), int(c.tool)}
        });
    }
    return out;
}

QVariantList BoardController::liveBanned() const {
    QVariantList out;
    if (!m_live) return out;
    for (const auto& u : m_live->bannedUsers())
        out.append(QVariantMap{{QStringLiteral("userId"), u.userId}, {QStringLiteral("displayName"), u.displayName}});
    return out;
}

QVariantList BoardController::liveLocks() const {
    if (!m_live || !m_canvas) return {};
    const QString me = m_live->localUserId();
    QHash<QString, QRgb> colorMap;
    for (const auto& p : m_live->peers()) colorMap.insert(p.userId, p.color);

    QVariantList out;
    for (const auto& l : m_live->locks()) {
        if (l.ownerUserId.isEmpty() || l.ownerUserId == me) continue;
        const auto obj = m_live->document().object(l.objectId);
        if (!obj) continue;
        const QRectF wbRect = worldBounds(*obj);
        const QPointF tl = m_canvas->toScreen(wbRect.topLeft());
        const QPointF br = m_canvas->toScreen(wbRect.bottomRight());
        const QRectF scr(tl, br);
        out.append(QVariantMap{
            {QStringLiteral("objectId"), l.objectId.toString(QUuid::WithoutBraces)},
            {QStringLiteral("ownerUserId"), l.ownerUserId},
            {QStringLiteral("ownerName"), l.ownerName},
            {QStringLiteral("color"), QColor::fromRgb(colorMap.value(l.ownerUserId, 0xff2563eb))},
            {QStringLiteral("x"), scr.x()},
            {QStringLiteral("y"), scr.y()},
            {QStringLiteral("width"), scr.width()},
            {QStringLiteral("height"), scr.height()}
        });
    }
    return out;
}

void BoardController::setLiveReadOnly(bool ro) {
    if (m_live) m_live->setReadOnly(ro);
}

void BoardController::setLiveLocked(bool locked) {
    if (m_live) m_live->setLocked(locked);
}

void BoardController::setLivePeerReadOnly(const QString& userId, bool ro) {
    if (m_live) m_live->setPeerReadOnly(userId, ro);
}

void BoardController::kickLivePeer(const QString& userId) {
    if (m_live) m_live->kickPeer(userId);
}

void BoardController::banLivePeer(const QString& userId) {
    if (m_live) m_live->banPeer(userId);
}

void BoardController::unbanLiveUser(const QString& userId) {
    if (m_live) m_live->unbanUser(userId);
}

void BoardController::endLiveRoom() {
    if (m_live) m_live->endRoom();
}

void BoardController::jumpToPeer(const QString& userId) {
    if (!m_live || !m_canvas) return;
    for (const auto& c : m_live->remoteCursors()) {
        if (c.userId == userId) {
            m_canvas->setView({c.boardPos, m_canvas->view().zoom}, true);
            return;
        }
    }
    emit liveNotice(tr("That participant hasn't moved their cursor yet."));
}

void BoardController::copyLiveRoomToLocal() {
    if (!m_live || m_liveCopying || !m_services.library) return;
    const QString code = m_live->roomInfo().code.trimmed().toUpper();
    if (m_services.cloud && !code.isEmpty()) {
        const QUuid existingId = m_services.cloud->copiedLocalBoardId(QStringLiteral("live:%1").arg(code));
        if (!existingId.isNull()) {
            const auto boards = m_services.library->boards();
            for (const BoardInfo& b : boards) {
                if (b.id == existingId) {
                    emit copyConflictDetected(existingId.toString(QUuid::WithoutBraces), b.title);
                    return;
                }
            }
        }
    }
    performCopyLiveRoomToLocal({});
}

void BoardController::copyLiveRoomToLocalResolved(bool replaceExisting, const QString& existingLocalId) {
    if (!m_live || m_liveCopying || !m_services.library) return;
    performCopyLiveRoomToLocal(replaceExisting ? QUuid::fromString(existingLocalId) : QUuid{});
}

void BoardController::performCopyLiveRoomToLocal(QUuid replaceLocalId) {
    if (m_services.textEditing->active()) m_services.textEditing->commit();
    m_liveCopying = true;
    emit liveChanged();

    const QString code = m_live->roomInfo().code.trimmed().toUpper();
    const bool replaced = !replaceLocalId.isNull();
    const QPointer<BoardController> self(this);
    const QPointer<ILiveSession> livePtr(m_live);
    drawThumbnail([self, livePtr, code, replaceLocalId, replaced](QImage thumb) {
        if (!self || !livePtr) {
            if (self) { self->m_liveCopying = false; emit self->liveChanged(); }
            return;
        }
        livePtr->copyToLocal(*self->m_services.library, thumb, [self, code, replaced](QUuid localId, CloudError err) {
            if (!self) return;
            self->m_liveCopying = false;
            emit self->liveChanged();
            if (err || localId.isNull()) {
                emit self->liveNotice(err.message.isEmpty() ? tr("Could not save a local copy.") : err.message);
                return;
            }
            if (self->m_services.cloud && !code.isEmpty()) {
                self->m_services.cloud->recordCopiedLocalBoard(QStringLiteral("live:%1").arg(code), localId);
            }
            emit self->liveCopiedToLocal(localId.toString(QUuid::WithoutBraces), replaced);
        }, replaceLocalId);
    });
}
}  // namespace wb
