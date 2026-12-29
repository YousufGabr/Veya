#include "LiveSession.h"
#include <QBuffer>
#include <QDateTime>
#include <algorithm>

namespace wb {
namespace {

constexpr int LockRenewIntervalMs = 10'000;
constexpr int LockPruneIntervalMs = 3'000;

QByteArray encodeThumbPng(const QImage& img) {
    if (img.isNull()) return {};
    QImage scaled = img;
    if (scaled.width() > 480 || scaled.height() > 300) {
        scaled = scaled.scaled(480, 300, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    QByteArray out;
    QBuffer buf(&out);
    if (!buf.open(QIODevice::WriteOnly)) return {};
    if (!scaled.save(&buf, "PNG")) return {};
    return out;
}

}  // namespace

LiveSession::LiveSession(std::shared_ptr<ILiveAssetStore> assetStore,
                         std::shared_ptr<ILiveTransport> transport,
                         QVector<PenProfile> initialPens,
                         QObject* parent)
    : ILiveSession(parent)
    , m_boardId(QUuid::createUuid())
    , m_pens(std::move(initialPens))
    , m_assetStore(std::move(assetStore))
    , m_transport(std::move(transport)) {
    connect(&m_document, &Document::localChanged, this, &LiveSession::onLocalDocumentChanged);

    if (m_assetStore) {
        connect(m_assetStore.get(), &ILiveAssetStore::assetReady, this, &ILiveSession::assetLoaded);
        connect(m_assetStore.get(), &ILiveAssetStore::assetUploadFailed, this, &ILiveSession::notice);
    }

    if (m_transport) {
        connect(m_transport.get(), &ILiveTransport::connectionStateChanged,
                this, &LiveSession::setConnectionState);
        connect(m_transport.get(), &ILiveTransport::serverMessageReceived,
                this, &LiveSession::applyServerMessage);
        connect(m_transport.get(), &ILiveTransport::closedWithError,
                this, &LiveSession::handleClosedWithError);
    }

    m_lockRenewTimer.setInterval(LockRenewIntervalMs);
    connect(&m_lockRenewTimer, &QTimer::timeout, this, &LiveSession::renewHeldLocks);
    m_lockRenewTimer.start();

    m_lockPruneTimer.setInterval(LockPruneIntervalMs);
    connect(&m_lockPruneTimer, &QTimer::timeout, this, &LiveSession::pruneExpiredLocks);
    m_lockPruneTimer.start();
}

LiveSession::~LiveSession() {
    m_lockRenewTimer.stop();
    m_lockPruneTimer.stop();
    if (m_transport) {
        m_transport->disconnect(this);
        m_transport->disconnectTransport();
    }
}

QUuid LiveSession::boardId() const { return m_boardId; }
bool LiveSession::readOnly() const { return m_info.ended || (m_info.readOnly && !isHost()); }
Document& LiveSession::document() { return m_document; }
IAssetStore& LiveSession::assets() { return *m_assetStore; }
QString LiveSession::title() const { return m_info.title; }
QVector<PenProfile> LiveSession::pens() const { return m_pens; }

void LiveSession::setPens(QVector<PenProfile> next) {
    if (next.isEmpty() || next.size() > MaxPens) return;
    if (m_pens == next) return;
    m_pens = std::move(next);
    emit pensChanged();
}

Viewport LiveSession::viewport() const { return m_viewport; }

void LiveSession::setViewport(Viewport v) {
    v.zoom = std::clamp(v.zoom, MinZoom, MaxZoom);
    m_viewport = v;
}

void LiveSession::setThumbnail(const QImage&) {}

BoardSnapshot LiveSession::snapshot() const {
    BoardSnapshot s = m_document.snapshot();
    s.boardId = m_boardId;
    s.title = m_info.title;
    s.pens = m_pens;
    s.view = m_viewport;
    return s;
}

SaveState LiveSession::saveState() const {
    if (m_connectionState == LiveConnectionState::Reconnecting
        || m_connectionState == LiveConnectionState::Connecting) {
        return SaveState::Saving;
    }
    return SaveState::Saved;
}

QString LiveSession::saveError() const { return {}; }
bool LiveSession::saveCopyTo(const QString&) { return false; }
bool LiveSession::flush(int) { return true; }

LiveRoomInfo LiveSession::roomInfo() const { return m_info; }
LiveConnectionState LiveSession::connectionState() const { return m_connectionState; }
QString LiveSession::localUserId() const { return m_localUserId; }
bool LiveSession::isHost() const { return !m_localUserId.isEmpty() && m_localUserId == m_info.hostUserId; }
bool LiveSession::isEnded() const { return m_info.ended; }

QVector<LivePeer> LiveSession::peers() const {
    QVector<LivePeer> out;
    out.reserve(m_peers.size());
    for (const auto& p : m_peers) out.append(p);
    std::sort(out.begin(), out.end(), [](const LivePeer& a, const LivePeer& b) {
        if (a.isHost != b.isHost) return a.isHost;
        return a.displayName.compare(b.displayName, Qt::CaseInsensitive) < 0;
    });
    return out;
}

QVector<LiveCursor> LiveSession::remoteCursors() const {
    QVector<LiveCursor> out;
    out.reserve(m_cursors.size());
    for (const auto& c : m_cursors) out.append(c);
    return out;
}

QVector<LiveLockState> LiveSession::locks() const {
    QVector<LiveLockState> out;
    out.reserve(m_locks.size());
    for (const auto& l : m_locks) out.append(l);
    return out;
}

std::optional<LiveLockState> LiveSession::lockFor(ObjectId id) const {
    const auto it = m_locks.constFind(id);
    if (it == m_locks.constEnd()) return std::nullopt;
    return *it;
}

bool LiveSession::isLockedByOther(ObjectId id) const {
    const auto it = m_locks.constFind(id);
    if (it == m_locks.constEnd()) return false;
    return !it->ownerUserId.isEmpty() && it->ownerUserId != m_localUserId;
}

QSet<ObjectId> LiveSession::lockedByOthers() const {
    QSet<ObjectId> out;
    for (auto it = m_locks.constBegin(); it != m_locks.constEnd(); ++it) {
        if (!it->ownerUserId.isEmpty() && it->ownerUserId != m_localUserId) {
            out.insert(it.key());
        }
    }
    return out;
}

void LiveSession::setRoomTitle(const QString& rawTitle) {
    const QString clean = rawTitle.trimmed().left(MaxLiveTitleChars);
    if (clean.isEmpty() || clean == m_info.title || readOnly()) return;
    const QString prevTitle = m_info.title;
    m_info.title = clean;
    emit titleChanged();
    emit roomInfoChanged();
    if (m_transport) {
        LiveOp op;
        op.clientOpId = nextClientOpId();
        op.title = clean;
        m_pendingOpPrevTitles.insert(op.clientOpId, prevTitle);
        m_transport->sendOp(op);
    }
}

void LiveSession::sendCursor(QPointF boardPos, ToolId tool) {
    if (m_info.ended || !m_transport) return;
    m_transport->sendCursor(boardPos, tool);
}

void LiveSession::acquireLock(ObjectId id) {
    if (id.isNull() || readOnly() || !m_transport) return;
    m_heldLocks.insert(id);
    m_transport->sendLockAcquire(id);
}

void LiveSession::releaseLock(ObjectId id) {
    if (id.isNull()) return;
    m_heldLocks.remove(id);
    if (m_transport && !m_info.ended) {
        m_transport->sendLockRelease(id);
    }
}

void LiveSession::setReadOnly(bool ro) {
    if (!isHost() || m_info.ended || !m_transport) return;
    m_transport->sendHostControl(LiveHostAction::SetReadOnly, ro);
}

void LiveSession::setLocked(bool locked) {
    if (!isHost() || m_info.ended || !m_transport) return;
    m_transport->sendHostControl(LiveHostAction::SetLocked, locked);
}

void LiveSession::kickPeer(const QString& userId) {
    if (!isHost() || m_info.ended || userId.isEmpty() || !m_transport) return;
    m_transport->sendHostControl(LiveHostAction::KickUser, std::nullopt, userId);
}

void LiveSession::endRoom() {
    if (!isHost() || m_info.ended || !m_transport) return;
    m_transport->sendHostControl(LiveHostAction::EndRoom);
}

void LiveSession::leaveRoom() {
    m_lockRenewTimer.stop();
    if (m_transport) {
        m_transport->disconnectTransport();
    }
    setConnectionState(LiveConnectionState::Disconnected);
}

bool LiveSession::canLiveUndo() const { return !readOnly() && m_undo.canUndo(); }
bool LiveSession::canLiveRedo() const { return !readOnly() && m_undo.canRedo(); }
QString LiveSession::liveUndoLabel() const { return m_undo.undoLabel(); }

QString LiveSession::liveUndo() {
    if (readOnly()) return {};
    const auto res = m_undo.popUndo(m_document, lockedByOthers());
    emit liveHistoryChanged();
    if (res.applied) {
        m_document.applyRemote(res.command);
        if (m_transport) {
            const QString opId = nextClientOpId();
            m_pendingOpCommands.insert(opId, res.command);
            m_transport->sendOp(commandToLiveOp(res.command, opId));
        }
    }
    if (!res.notice.isEmpty()) emit notice(res.notice);
    return res.notice;
}

QString LiveSession::liveRedo() {
    if (readOnly()) return {};
    const auto res = m_undo.popRedo(m_document, lockedByOthers());
    emit liveHistoryChanged();
    if (res.applied) {
        m_document.applyRemote(res.command);
        if (m_transport) {
            const QString opId = nextClientOpId();
            m_pendingOpCommands.insert(opId, res.command);
            m_transport->sendOp(commandToLiveOp(res.command, opId));
        }
    }
    if (!res.notice.isEmpty()) emit notice(res.notice);
    return res.notice;
}

void LiveSession::ensureAllAssetsLoaded(std::function<void(CloudError)> cb) {
    if (!m_assetStore) {
        if (cb) cb({});
        return;
    }
    m_assetStore->fetchAllMissing(std::move(cb));
}

void LiveSession::copyToLocal(IBoardLibrary& library, const QImage& thumbnail,
                              std::function<void(QUuid localId, CloudError)> cb) {
    const QPointer<LiveSession> guard(this);
    const QPointer<IBoardLibrary> libGuard(&library);
    ensureAllAssetsLoaded([guard, libGuard, thumbnail, cb = std::move(cb)](CloudError err) mutable {
        if (err) {
            if (cb) cb(QUuid(), err);
            return;
        }
        if (!guard || !libGuard) {
            if (cb) cb(QUuid(), {CloudErrorCode::Cancelled, QStringLiteral("Session closed.")});
            return;
        }
        BoardSnapshot snap = guard->m_document.snapshot();
        snap.boardId = QUuid::createUuid();
        snap.title = guard->m_info.title.isEmpty() ? QStringLiteral("Live Room") : guard->m_info.title;
        snap.pens.clear();  // IBoardLibrary::add fills the user's default pen preset
        snap.view = guard->m_viewport;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        snap.created = now;
        snap.modified = now;

        const AssetMap allAssets = guard->m_assetStore ? guard->m_assetStore->allLoadedAssets() : AssetMap{};
        const QByteArray thumbPng = encodeThumbPng(thumbnail);
        const auto added = libGuard->add(snap, allAssets, thumbPng);
        if (!added) {
            if (cb) cb(QUuid(), {CloudErrorCode::ServerError, added.error});
            return;
        }
        if (cb) cb(*added.value, {});
    });
}

void LiveSession::setConnectionState(LiveConnectionState state) {
    if (m_connectionState == state) return;
    m_connectionState = state;
    emit connectionStateChanged();
    emit saveStateChanged();
}

void LiveSession::onLocalDocumentChanged(const Command& delta) {
    if (m_info.ended) return;
    m_undo.record(delta);
    emit liveHistoryChanged();

    if (!m_transport) return;
    const QVector<ShareAssetMeta> addedAssets =
        m_assetStore ? m_assetStore->takeNewlyAddedMetas() : QVector<ShareAssetMeta>{};
    const QString opId = nextClientOpId();
    const LiveOp op = commandToLiveOp(delta, opId, std::nullopt, addedAssets);
    if (!op.changes.isEmpty() || op.styleCbor.has_value() || !op.addedAssets.isEmpty()) {
        if (m_pendingOpCommands.size() >= 500) m_pendingOpCommands.clear();
        m_pendingOpCommands.insert(opId, delta);
        m_transport->sendOp(op);
    }
}

void LiveSession::applyServerMessage(const LiveServerMsg& msg) {
    std::visit([this](const auto& v) {
        using T = std::decay_t<decltype(v)>;

        if constexpr (std::is_same_v<T, LiveWelcomeMsg>) {
            handleWelcome(v);
        } else if constexpr (std::is_same_v<T, LiveAckMsg>) {
            if (v.seq > m_lastSeq) m_lastSeq = v.seq;
            m_pendingOpCommands.remove(v.clientOpId);
            m_pendingOpPrevTitles.remove(v.clientOpId);
        } else if constexpr (std::is_same_v<T, LiveOpMsg>) {
            handleRemoteOp(v.op);
        } else if constexpr (std::is_same_v<T, LiveCursorMsg>) {
            if (v.cursor.userId != m_localUserId) {
                m_cursors.insert(v.cursor.userId, v.cursor);
                emit cursorsChanged();
            }
        } else if constexpr (std::is_same_v<T, LivePresenceMsg>) {
            if (v.joined) {
                m_peers.insert(v.peer.userId, v.peer);
            } else {
                m_peers.remove(v.peer.userId);
                if (m_cursors.remove(v.peer.userId)) emit cursorsChanged();
            }
            emit peersChanged();
        } else if constexpr (std::is_same_v<T, LiveLockStateMsg>) {
            if (v.lock.ownerUserId.isEmpty() || v.lock.expiresAt == 0) {
                m_locks.remove(v.lock.objectId);
                m_heldLocks.remove(v.lock.objectId);
            } else {
                m_locks.insert(v.lock.objectId, v.lock);
                if (v.lock.ownerUserId != m_localUserId) {
                    m_heldLocks.remove(v.lock.objectId);
                }
            }
            emit locksChanged();
        } else if constexpr (std::is_same_v<T, LiveRoomSettingsMsg>) {
            const bool titleDif = (m_info.title != v.title);
            m_info.readOnly = v.readOnly;
            m_info.locked = v.locked;
            m_info.title = v.title;
            if (titleDif) emit titleChanged();
            emit roomInfoChanged();
            emit liveHistoryChanged();
        } else if constexpr (std::is_same_v<T, LiveRoomEndedMsg>) {
            m_info.ended = true;
            m_info.readOnly = true;
            m_info.assetGraceUntil = v.assetGraceUntil;
            m_locks.clear();
            m_heldLocks.clear();
            m_cursors.clear();
            m_pendingOpCommands.clear();
            m_pendingOpPrevTitles.clear();
            m_lockRenewTimer.stop();
            setConnectionState(LiveConnectionState::Ended);
            emit locksChanged();
            emit cursorsChanged();
            emit roomInfoChanged();
            emit liveHistoryChanged();
            emit roomEnded(v.reason, v.assetGraceUntil);
        } else if constexpr (std::is_same_v<T, LiveAssetReadyMsg>) {
            if (m_assetStore) m_assetStore->onRemoteAssetCommitted(v.asset);
        } else if constexpr (std::is_same_v<T, LiveErrorMsg>) {
            if (!v.clientOpId.isEmpty()) {
                if (m_pendingOpCommands.contains(v.clientOpId)) {
                    Command rejected = m_pendingOpCommands.take(v.clientOpId);
                    for (Change& ch : rejected.changes) std::swap(ch.before, ch.after);
                    std::reverse(rejected.changes.begin(), rejected.changes.end());
                    if (rejected.style) std::swap(rejected.style->first, rejected.style->second);
                    m_document.applyRemote(std::move(rejected));
                }
                if (m_pendingOpPrevTitles.contains(v.clientOpId)) {
                    const QString prev = m_pendingOpPrevTitles.take(v.clientOpId);
                    if (m_info.title != prev) {
                        m_info.title = prev;
                        emit titleChanged();
                        emit roomInfoChanged();
                    }
                }
            }
            if (!v.message.isEmpty()) emit notice(v.message);
        } else if constexpr (std::is_same_v<T, LivePongMsg>) {
            // Keepalive handled by transport.
        }
    }, msg);
}

void LiveSession::handleWelcome(const LiveWelcomeMsg& w) {
    const bool titleChangedNow = (m_info.title != w.title);
    m_localUserId = w.userId;
    m_info.code = w.code;
    m_info.hostUserId = w.hostUserId;
    m_info.title = w.title;
    m_info.readOnly = w.readOnly;
    m_info.locked = w.locked;
    m_info.ended = false;
    m_lastSeq = w.seq;

    if (m_assetStore && !w.assets.isEmpty()) {
        m_assetStore->registerRemoteAssets(w.assets);
    }

    m_peers.clear();
    for (const auto& p : w.peers) m_peers.insert(p.userId, p);

    m_locks.clear();
    for (const auto& l : w.locks) {
        if (!l.ownerUserId.isEmpty()) m_locks.insert(l.objectId, l);
    }

    if (!w.catchUp) {
        BoardSnapshot snap;
        snap.boardId = m_boardId;
        snap.title = w.title;
        snap.pens = m_pens;
        snap.view = m_viewport;
        if (!w.styleCbor.isEmpty()) {
            if (const auto st = decodeStyle(w.styleCbor)) {
                snap.style = *st.value;
            }
        }
        snap.objects.reserve(w.objects.size());
        for (const auto& blob : w.objects) {
            if (const auto obj = decodeObject(blob.cbor)) {
                snap.objects.append(*obj.value);
            }
        }
        m_document.load(snap);
        m_undo.clear();
        m_pendingOpCommands.clear();
        m_pendingOpPrevTitles.clear();
    } else {
        for (const auto& op : w.ops) {
            handleRemoteOp(op);
        }
    }

    setConnectionState(LiveConnectionState::Connected);
    if (titleChangedNow) emit titleChanged();
    emit roomInfoChanged();
    emit peersChanged();
    emit locksChanged();
    emit liveHistoryChanged();
}

void LiveSession::handleRemoteOp(const LiveOp& op) {
    if (op.seq > m_lastSeq) m_lastSeq = op.seq;
    if (m_assetStore && !op.addedAssets.isEmpty()) {
        m_assetStore->registerRemoteAssets(op.addedAssets);
    }
    if (op.title.has_value() && *op.title != m_info.title) {
        m_info.title = *op.title;
        emit titleChanged();
        emit roomInfoChanged();
    }
    const auto cmd = liveOpToCommand(op);
    if (cmd && (!cmd.value->changes.isEmpty() || cmd.value->style.has_value())) {
        m_document.applyRemote(*cmd.value);
    }
}

void LiveSession::handleClosedWithError(int closeCode, const QString& reason) {
    if (closeCode == LiveCloseForbidden) {
        m_lockRenewTimer.stop();
        setConnectionState(LiveConnectionState::Disconnected);
        emit kicked(reason.isEmpty() ? QStringLiteral("Removed from the live room.") : reason);
    } else if (closeCode == LiveCloseReplaced) {
        m_lockRenewTimer.stop();
        setConnectionState(LiveConnectionState::Disconnected);
        emit replacedByOtherDevice();
    } else if (!reason.isEmpty()) {
        emit notice(reason);
    }
}

void LiveSession::pruneExpiredLocks() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    bool removedAny = false;
    for (auto it = m_locks.begin(); it != m_locks.end();) {
        if (it->expiresAt > 0 && it->expiresAt <= now) {
            it = m_locks.erase(it);
            removedAny = true;
        } else {
            ++it;
        }
    }
    if (removedAny) emit locksChanged();
}

void LiveSession::renewHeldLocks() {
    if (!m_transport || m_info.ended || m_connectionState != LiveConnectionState::Connected) return;
    for (const ObjectId& id : std::as_const(m_heldLocks)) {
        m_transport->sendLockAcquire(id);
    }
}

QString LiveSession::nextClientOpId() const {
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

}  // namespace wb
