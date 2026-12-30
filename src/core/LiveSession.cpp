#include "LiveSession.h"
#include <QBuffer>
#include <QDateTime>
#include <algorithm>

namespace wb {
namespace {

constexpr int LockRenewIntervalMs = 10'000;
constexpr int LockPruneIntervalMs = 3'000;
constexpr int LiveGestureThrottleMs = 100;
constexpr int MotionStepMs = 8;             // the canvas and the interface draw at most once per frame anyway
constexpr int OpCoalesceMs = 150;
constexpr qint64 RemoteGestureStaleMs = 6'000;
constexpr qsizetype MaxInkPointsPerChunk = MaxLiveInkBytes / 12;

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

    m_liveInkTimer.setSingleShot(true);
    connect(&m_liveInkTimer, &QTimer::timeout, this, &LiveSession::flushPendingLiveInk);

    m_livePreviewTimer.setSingleShot(true);
    connect(&m_livePreviewTimer, &QTimer::timeout, this, &LiveSession::flushPendingPreview);

    m_motionClock.start();
    m_motionTimer.setTimerType(Qt::PreciseTimer);
    m_motionTimer.setInterval(MotionStepMs);
    connect(&m_motionTimer, &QTimer::timeout, this, &LiveSession::playMotion);

    m_opCoalesceTimer.setSingleShot(true);
    connect(&m_opCoalesceTimer, &QTimer::timeout, this, &LiveSession::flushPendingMergedOp);
}

LiveSession::~LiveSession() {
    flushPendingMergedOp();
    m_lockRenewTimer.stop();
    m_lockPruneTimer.stop();
    m_liveInkTimer.stop();
    m_livePreviewTimer.stop();
    m_opCoalesceTimer.stop();
    m_motionTimer.stop();
    if (m_transport) {
        m_transport->disconnect(this);
        m_transport->disconnectTransport();
    }
}

QUuid LiveSession::boardId() const { return m_boardId; }
bool LiveSession::readOnly() const { return m_info.ended || !canEdit(m_localUserId); }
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
    if (m_transport) m_transport->setZoomHint(v.zoom);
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

bool LiveSession::canEdit(const QString& userId) const {
    if (!userId.isEmpty() && userId == m_info.hostUserId) return true;
    const auto it = m_peers.constFind(userId);
    const LiveAccess access = it == m_peers.constEnd() ? LiveAccess::Room : it->access;
    return access == LiveAccess::Room ? !m_info.readOnly : access == LiveAccess::Edit;
}

QVector<LiveCursor> LiveSession::remoteCursors() const {
    return m_motion.cursors();
}

QVector<LiveBannedUser> LiveSession::bannedUsers() const { return m_banned; }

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
    flushPendingMergedOp();
    const QString prevTitle = m_info.title;
    m_info.title = clean;
    emit titleChanged();
    emit roomInfoChanged();
    if (m_transport) {
        LiveOp op;
        op.clientOpId = nextClientOpId();
        op.title = clean;
        if (m_pendingOpPrevTitles.size() >= 500) m_pendingOpPrevTitles.removeFirst();
        m_pendingOpPrevTitles.append({op.clientOpId, prevTitle});
        m_transport->sendOp(op);
    }
}

void LiveSession::sendCursor(QPointF boardPos, ToolId tool) {
    if (m_info.ended || !m_transport || !hasOtherPeers()) return;
    if (m_localInkActive) return;           // the others show the pointer at the end of the ink
    m_transport->sendCursor(boardPos, tool);
}

void LiveSession::sendLiveInk(const LiveInk& ink) {
    if (m_info.ended || readOnly() || !m_transport || !hasOtherPeers() || ink.stroke.points.isEmpty()) return;
    const bool sameStroke = m_localInkActive
        && m_pendingLocalInk.origin == ink.origin
        && m_pendingLocalInk.stroke.texture == ink.stroke.texture
        && m_pendingLocalInk.stroke.color == ink.stroke.color
        && m_pendingLocalInk.stroke.thickness == ink.stroke.thickness
        && ink.stablePoints >= m_localInkSentStable
        && ink.stroke.points.size() >= m_localInkSentStable;
    if (!sameStroke) {
        m_localInkActive = true;
        m_localInkResetPending = true;
        m_localInkSentStable = m_localInkSentPoints = 0;
    }
    m_pendingLocalInk = ink;
    m_hasPendingLocalInk = true;
    if (!m_liveInkElapsed.isValid() || m_liveInkElapsed.elapsed() >= LiveGestureThrottleMs) {
        flushPendingLiveInk();
    } else if (!m_liveInkTimer.isActive()) {
        const int waitMs = std::max(1, LiveGestureThrottleMs - int(m_liveInkElapsed.elapsed()));
        m_liveInkTimer.start(waitMs);
    }
}

void LiveSession::clearLiveInk() {
    m_liveInkTimer.stop();
    m_hasPendingLocalInk = false;
    if (!m_localInkActive) return;
    m_localInkActive = false;
    m_localInkResetPending = false;
    m_localInkSentStable = m_localInkSentPoints = 0;
    m_pendingLocalInk = {};
    if (!m_info.ended && m_transport && hasOtherPeers()) {
        LiveInkChunk doneChunk;
        doneChunk.done = true;
        m_transport->sendLiveInk(doneChunk);
    }
}

void LiveSession::flushPendingLiveInk() {
    m_liveInkTimer.stop();
    if (!m_hasPendingLocalInk || m_info.ended || readOnly() || !m_transport || !hasOtherPeers()) {
        m_hasPendingLocalInk = false;
        return;
    }
    // Without the predicted points, which are only a guess for the screen of the one who draws. From the first
    // point that was not final last time, because the end of the stroke has been calculated again since.
    const qsizetype totalPoints = std::max<qsizetype>(m_pendingLocalInk.stablePoints,
        m_pendingLocalInk.stroke.points.size() - m_pendingLocalInk.predictedPoints);
    const qsizetype from = m_localInkSentStable;
    const qsizetype count = std::min(totalPoints - from, MaxInkPointsPerChunk);
    if (count <= 0) {
        m_hasPendingLocalInk = false;
        return;
    }

    LiveInkChunk chunk;
    chunk.reset = std::exchange(m_localInkResetPending, false);
    chunk.origin = m_pendingLocalInk.origin;
    chunk.texture = m_pendingLocalInk.stroke.texture;
    chunk.color = m_pendingLocalInk.stroke.color;
    chunk.thickness = m_pendingLocalInk.stroke.thickness;
    chunk.from = int(from);
    chunk.points = m_pendingLocalInk.stroke.points.sliced(from, count);
    m_localInkSentPoints = from + count;
    m_localInkSentStable = std::min<qsizetype>(m_pendingLocalInk.stablePoints, m_localInkSentPoints);
    chunk.stablePoints = int(m_localInkSentStable);

    m_liveInkElapsed.restart();
    m_transport->sendLiveInk(chunk);

    if (m_localInkSentPoints < totalPoints) {
        m_liveInkTimer.start(LiveGestureThrottleMs);
    } else {
        m_hasPendingLocalInk = false;
    }
}

void LiveSession::sendLivePreview(const QVector<ObjectPtr>& objects) {
    if (objects.isEmpty()) {
        m_livePreviewTimer.stop();
        m_hasPendingPreview = false;
        if (m_localPreviewActive) {
            m_localPreviewActive = false;
            if (!m_info.ended && m_transport && hasOtherPeers()) {
                LivePreviewUpdate clr;
                clr.kind = LivePreviewKind::Clear;
                m_transport->sendLivePreview(clr);
            }
        }
        return;
    }
    if (m_info.ended || readOnly() || !m_transport || !hasOtherPeers()) return;
    if (objects.size() > MaxLivePreviewObjects) return;

    LivePreviewUpdate upd;
    upd.kind = LivePreviewKind::Objects;
    qsizetype totalBytes = 0;
    upd.objectCbors.reserve(objects.size());
    for (const auto& o : objects) {
        if (!o) continue;
        QByteArray blob = encodeObject(*o);
        if (blob.isEmpty() || blob.size() > MaxLiveObjectCborBytes) return;
        totalBytes += blob.size();
        if (totalBytes > MaxLivePreviewTotalBytes) return;
        upd.objectCbors.append(std::move(blob));
    }
    if (upd.objectCbors.isEmpty()) return;

    m_localPreviewActive = true;
    m_pendingPreview = std::move(upd);
    m_hasPendingPreview = true;
    if (!m_livePreviewElapsed.isValid() || m_livePreviewElapsed.elapsed() >= LiveGestureThrottleMs) {
        flushPendingPreview();
    } else if (!m_livePreviewTimer.isActive()) {
        const int waitMs = std::max(1, LiveGestureThrottleMs - int(m_livePreviewElapsed.elapsed()));
        m_livePreviewTimer.start(waitMs);
    }
}

void LiveSession::sendLiveLift(const QSet<ObjectId>& ids, const QTransform& transform) {
    if (ids.isEmpty()) {
        m_livePreviewTimer.stop();
        m_hasPendingPreview = false;
        if (m_localPreviewActive) {
            m_localPreviewActive = false;
            if (!m_info.ended && m_transport && hasOtherPeers()) {
                LivePreviewUpdate clr;
                clr.kind = LivePreviewKind::Clear;
                m_transport->sendLivePreview(clr);
            }
        }
        return;
    }
    if (m_info.ended || readOnly() || !m_transport || !hasOtherPeers()) return;
    if (ids.size() > MaxLivePreviewIds) return;

    LivePreviewUpdate upd;
    upd.kind = LivePreviewKind::Lift;
    upd.ids.reserve(ids.size());
    for (const ObjectId& id : ids) {
        if (!id.isNull()) upd.ids.append(id);
    }
    if (upd.ids.isEmpty()) return;
    upd.transform = transform;

    m_localPreviewActive = true;
    m_pendingPreview = std::move(upd);
    m_hasPendingPreview = true;
    if (!m_livePreviewElapsed.isValid() || m_livePreviewElapsed.elapsed() >= LiveGestureThrottleMs) {
        flushPendingPreview();
    } else if (!m_livePreviewTimer.isActive()) {
        const int waitMs = std::max(1, LiveGestureThrottleMs - int(m_livePreviewElapsed.elapsed()));
        m_livePreviewTimer.start(waitMs);
    }
}

void LiveSession::flushPendingPreview() {
    m_livePreviewTimer.stop();
    if (!m_hasPendingPreview || m_info.ended || readOnly() || !m_transport || !hasOtherPeers()) {
        m_hasPendingPreview = false;
        return;
    }
    LivePreviewUpdate upd = std::move(m_pendingPreview);
    m_pendingPreview = {};
    m_hasPendingPreview = false;
    m_livePreviewElapsed.restart();
    m_transport->sendLivePreview(upd);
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

void LiveSession::setPeerReadOnly(const QString& userId, bool ro) {
    if (!isHost() || m_info.ended || userId.isEmpty() || !m_transport) return;
    m_transport->sendHostControl(LiveHostAction::SetUserReadOnly, ro, userId);
}

void LiveSession::kickPeer(const QString& userId) {
    if (!isHost() || m_info.ended || userId.isEmpty() || !m_transport) return;
    m_transport->sendHostControl(LiveHostAction::KickUser, std::nullopt, userId);
}

void LiveSession::banPeer(const QString& userId) {
    if (!isHost() || m_info.ended || userId.isEmpty() || !m_transport) return;
    m_transport->sendHostControl(LiveHostAction::BanUser, std::nullopt, userId);
}

void LiveSession::unbanUser(const QString& userId) {
    if (!isHost() || m_info.ended || userId.isEmpty() || !m_transport) return;
    m_transport->sendHostControl(LiveHostAction::UnbanUser, std::nullopt, userId);
}

void LiveSession::endRoom() {
    if (!isHost() || m_info.ended || !m_transport) return;
    flushPendingMergedOp();
    m_transport->sendHostControl(LiveHostAction::EndRoom);
}

void LiveSession::leaveRoom() {
    flushPendingMergedOp();
    m_lockRenewTimer.stop();
    m_liveInkTimer.stop();
    m_livePreviewTimer.stop();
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
    flushPendingMergedOp();
    const auto res = m_undo.popUndo(m_document, lockedByOthers());
    emit liveHistoryChanged();
    if (res.applied) {
        m_document.applyRemote(res.command);
        if (m_transport) {
            const QString opId = nextClientOpId();
            if (m_pendingOps.size() >= 500) m_pendingOps.removeFirst();
            m_pendingOps.append({opId, res.command});
            m_transport->sendOp(commandToLiveOp(res.command, opId));
        }
    }
    if (!res.notice.isEmpty()) emit notice(res.notice);
    return res.notice;
}

QString LiveSession::liveRedo() {
    if (readOnly()) return {};
    flushPendingMergedOp();
    const auto res = m_undo.popRedo(m_document, lockedByOthers());
    emit liveHistoryChanged();
    if (res.applied) {
        m_document.applyRemote(res.command);
        if (m_transport) {
            const QString opId = nextClientOpId();
            if (m_pendingOps.size() >= 500) m_pendingOps.removeFirst();
            m_pendingOps.append({opId, res.command});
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
                              std::function<void(QUuid localId, CloudError)> cb,
                              QUuid replaceLocalId) {
    flushPendingMergedOp();
    const QPointer<LiveSession> guard(this);
    const QPointer<IBoardLibrary> libGuard(&library);
    ensureAllAssetsLoaded([guard, libGuard, thumbnail, replaceLocalId, cb = std::move(cb)](CloudError err) mutable {
        if (err) {
            if (cb) cb(QUuid(), err);
            return;
        }
        if (!guard || !libGuard) {
            if (cb) cb(QUuid(), {CloudErrorCode::Cancelled, QStringLiteral("Session closed.")});
            return;
        }
        BoardSnapshot snap = guard->m_document.snapshot();
        snap.boardId = replaceLocalId.isNull() ? QUuid::createUuid() : replaceLocalId;
        snap.title = guard->m_info.title.isEmpty() ? QStringLiteral("Live Room") : guard->m_info.title;
        snap.pens.clear();  // IBoardLibrary::add fills the user's default pen preset
        snap.view = guard->m_viewport;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        snap.created = now;
        snap.modified = now;

        const AssetMap allAssets = guard->m_assetStore ? guard->m_assetStore->allLoadedAssets() : AssetMap{};
        const QByteArray thumbPng = encodeThumbPng(thumbnail);
        const auto saved = replaceLocalId.isNull()
            ? libGuard->add(snap, allAssets, thumbPng)
            : libGuard->replace(replaceLocalId, snap, allAssets, thumbPng);
        if (!saved) {
            if (cb) cb(QUuid(), {CloudErrorCode::ServerError, saved.error});
            return;
        }
        if (cb) cb(*saved.value, {});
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

    if (!delta.mergeKey.isEmpty() && addedAssets.isEmpty() && !delta.style.has_value()
        && !delta.changes.isEmpty()) {
        if (m_hasPendingMergedCmd && m_pendingMergedCmd.mergeKey != delta.mergeKey) {
            flushPendingMergedOp();
        }
        if (!m_hasPendingMergedCmd) {
            m_pendingMergedCmd = delta;
            m_hasPendingMergedCmd = true;
        } else {
            for (const Change& ch : delta.changes) {
                const ObjectId id = ch.after ? ch.after->id : ch.before ? ch.before->id : ObjectId();
                if (id.isNull()) continue;
                bool merged = false;
                for (Change& existing : m_pendingMergedCmd.changes) {
                    const ObjectId eid = existing.after ? existing.after->id
                                       : existing.before ? existing.before->id : ObjectId();
                    if (eid == id) {
                        existing.after = ch.after;
                        merged = true;
                        break;
                    }
                }
                if (!merged) m_pendingMergedCmd.changes.append(ch);
            }
        }
        if (!m_opCoalesceTimer.isActive()) {
            m_opCoalesceTimer.start(OpCoalesceMs);
        }
        return;
    }

    flushPendingMergedOp();
    sendCommandOpNow(delta, addedAssets);
}

void LiveSession::sendCommandOpNow(const Command& delta, const QVector<ShareAssetMeta>& addedAssets) {
    if (!m_transport || m_info.ended) return;
    const QString opId = nextClientOpId();
    const LiveOp op = commandToLiveOp(delta, opId, std::nullopt, addedAssets);
    if (!op.changes.isEmpty() || op.styleCbor.has_value() || !op.addedAssets.isEmpty()) {
        if (m_pendingOps.size() >= 500) m_pendingOps.removeFirst();
        m_pendingOps.append({opId, delta});
        m_transport->sendOp(op);
    }
}

void LiveSession::flushPendingMergedOp() {
    m_opCoalesceTimer.stop();
    if (!m_hasPendingMergedCmd) return;
    m_hasPendingMergedCmd = false;
    Command cmd = std::move(m_pendingMergedCmd);
    m_pendingMergedCmd = {};
    if (!m_info.ended && m_transport) {
        sendCommandOpNow(cmd, {});
    }
}

void LiveSession::clearRemoteGesturesFor(const QString& userId) {
    m_remoteGestureUpdatedAt.remove(userId);
    const bool drew = m_motion.hasInk(userId);
    m_motion.endInk(userId, m_motionClock.elapsed());
    m_motion.endLift(userId);
    if (drew) {
        emit remoteLiveInkChanged(userId, std::nullopt);
        playMotion();
    }
    emit remotePreviewChanged(userId, {});
    emit remoteLiftChanged(userId, {}, {});
}

void LiveSession::clearAllRemoteGestures() {
    const QStringList gestureUsers = m_remoteGestureUpdatedAt.keys();
    m_remoteGestureUpdatedAt.clear();
    m_motion.clear();
    m_motionTimer.stop();
    for (const QString& uid : gestureUsers) {
        emit remoteLiveInkChanged(uid, std::nullopt);
        emit remotePreviewChanged(uid, {});
        emit remoteLiftChanged(uid, {}, {});
    }
}

void LiveSession::playMotion() {
    const LiveMotion::Frame f = m_motion.step(m_motionClock.elapsed());
    if (!m_motion.moving()) m_motionTimer.stop();
    else if (!m_motionTimer.isActive()) m_motionTimer.start();
    for (const QString& uid : f.inks) emit remoteLiveInkChanged(uid, m_motion.ink(uid));
    for (const QString& uid : f.lifts) emit remoteLiftChanged(uid, m_motion.liftedIds(uid), m_motion.lifted(uid));
    if (f.cursors) emit cursorsChanged();
}

void LiveSession::applyServerMessage(const LiveServerMsg& msg) {
    std::visit([this](const auto& v) {
        using T = std::decay_t<decltype(v)>;

        if constexpr (std::is_same_v<T, LiveWelcomeMsg>) {
            handleWelcome(v);
        } else if constexpr (std::is_same_v<T, LiveAckMsg>) {
            if (v.seq > m_lastSeq) m_lastSeq = v.seq;
            m_pendingOps.removeIf([&](const PendingOp& p) { return p.clientOpId == v.clientOpId; });
            m_pendingOpPrevTitles.removeIf([&](const QPair<QString, QString>& p) { return p.first == v.clientOpId; });
        } else if constexpr (std::is_same_v<T, LiveOpMsg>) {
            handleRemoteOp(v.op);
        } else if constexpr (std::is_same_v<T, LiveCursorMsg>) {
            if (v.cursor.userId != m_localUserId) {
                m_motion.cursor(v.cursor, m_motionClock.elapsed());
                playMotion();
            }
        } else if constexpr (std::is_same_v<T, LiveInkMsg>) {
            const QString& uid = v.chunk.userId;
            if (uid == m_localUserId) return;
            if (v.chunk.done) {
                m_remoteGestureUpdatedAt.remove(uid);
                m_motion.endInk(uid, m_motionClock.elapsed());
                emit remoteLiveInkChanged(uid, std::nullopt);
            } else {
                m_motion.ink(v.chunk, m_motionClock.elapsed());
                m_remoteGestureUpdatedAt.insert(uid, QDateTime::currentMSecsSinceEpoch());
            }
            playMotion();
        } else if constexpr (std::is_same_v<T, LivePreviewMsg>) {
            const QString& uid = v.preview.userId;
            if (uid == m_localUserId) return;
            if (v.preview.kind == LivePreviewKind::Clear) {
                m_remoteGestureUpdatedAt.remove(uid);
                m_motion.endLift(uid);
                emit remotePreviewChanged(uid, {});
                emit remoteLiftChanged(uid, {}, {});
            } else if (v.preview.kind == LivePreviewKind::Objects) {
                QVector<ObjectPtr> decoded;
                decoded.reserve(v.preview.objectCbors.size());
                for (const QByteArray& b : v.preview.objectCbors) {
                    if (const auto obj = decodeObject(b)) {
                        decoded.append(*obj.value);
                    }
                }
                if (!decoded.isEmpty()) {
                    m_remoteGestureUpdatedAt.insert(uid, QDateTime::currentMSecsSinceEpoch());
                    m_motion.endLift(uid);
                    emit remoteLiftChanged(uid, {}, {});
                    emit remotePreviewChanged(uid, decoded);
                }
            } else if (v.preview.kind == LivePreviewKind::Lift) {
                QSet<ObjectId> idSet;
                idSet.reserve(v.preview.ids.size());
                for (const ObjectId& id : v.preview.ids) idSet.insert(id);
                if (!idSet.isEmpty()) {
                    m_remoteGestureUpdatedAt.insert(uid, QDateTime::currentMSecsSinceEpoch());
                    emit remotePreviewChanged(uid, {});
                    m_motion.lift(uid, idSet, v.preview.transform, m_motionClock.elapsed());
                    playMotion();
                }
            }
        } else if constexpr (std::is_same_v<T, LivePresenceMsg>) {
            if (v.joined) {
                m_peers.insert(v.peer.userId, v.peer);
            } else {
                m_peers.remove(v.peer.userId);
                clearRemoteGesturesFor(v.peer.userId);
                m_motion.remove(v.peer.userId);
                emit cursorsChanged();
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
        } else if constexpr (std::is_same_v<T, LiveUserAccessMsg>) {
            const auto it = m_peers.find(v.userId);
            if (it == m_peers.end()) return;            // comes with the person when they join
            const bool before = readOnly();
            it->access = v.access;
            emit peersChanged();
            if (v.userId == m_localUserId) {
                emit roomInfoChanged();
                emit liveHistoryChanged();
                if (readOnly() != before)
                    emit notice(before ? tr("The host lets you edit now.") : tr("The host set you to view only."));
            }
        } else if constexpr (std::is_same_v<T, LiveBanListMsg>) {
            if (m_banned != v.users) {
                m_banned = v.users;
                emit bannedUsersChanged();
            }
        } else if constexpr (std::is_same_v<T, LiveRoomEndedMsg>) {
            m_info.ended = true;
            m_info.readOnly = true;
            m_info.assetGraceUntil = v.assetGraceUntil;
            m_locks.clear();
            m_heldLocks.clear();
            m_pendingOps.clear();
            m_pendingOpPrevTitles.clear();
            m_lockRenewTimer.stop();
            m_liveInkTimer.stop();
            m_livePreviewTimer.stop();
            m_opCoalesceTimer.stop();
            m_hasPendingMergedCmd = false;
            m_pendingMergedCmd = {};
            clearAllRemoteGestures();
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
                for (qsizetype i = 0; i < m_pendingOps.size(); ++i) {
                    if (m_pendingOps[i].clientOpId != v.clientOpId) continue;
                    Command rejected = std::move(m_pendingOps[i].command);
                    m_pendingOps.removeAt(i);
                    for (Change& ch : rejected.changes) std::swap(ch.before, ch.after);
                    std::reverse(rejected.changes.begin(), rejected.changes.end());
                    if (rejected.style) std::swap(rejected.style->first, rejected.style->second);
                    m_document.applyRemote(std::move(rejected));
                    break;
                }
                for (qsizetype i = 0; i < m_pendingOpPrevTitles.size(); ++i) {
                    if (m_pendingOpPrevTitles[i].first != v.clientOpId) continue;
                    const QString prev = m_pendingOpPrevTitles[i].second;
                    m_pendingOpPrevTitles.removeAt(i);
                    if (m_info.title != prev) {
                        m_info.title = prev;
                        emit titleChanged();
                        emit roomInfoChanged();
                    }
                    break;
                }
            }
            if (!v.message.isEmpty()) emit notice(v.message);
        } else if constexpr (std::is_same_v<T, LivePongMsg>) {
            // Keepalive handled by transport.
        }
    }, msg);
}

void LiveSession::handleWelcome(const LiveWelcomeMsg& w) {
    const QString prevLocalTitle = m_info.title;
    const bool keepPendingTitle = !w.catchUp && !m_pendingOpPrevTitles.isEmpty() && !prevLocalTitle.isEmpty();
    const QString nextTitle = keepPendingTitle ? prevLocalTitle : w.title;
    const bool titleChangedNow = (m_info.title != nextTitle);
    m_localUserId = w.userId;
    m_info.code = w.code;
    m_info.hostUserId = w.hostUserId;
    m_info.title = nextTitle;
    m_info.readOnly = w.readOnly;
    m_info.locked = w.locked;
    m_info.ended = false;
    m_lastSeq = w.seq;
    if (!m_banned.isEmpty()) {              // the server sends the list again if there is one
        m_banned.clear();
        emit bannedUsersChanged();
    }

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
        // Preserve unacked local ops across full reload until the server acks or rejects them.
        for (const PendingOp& pending : std::as_const(m_pendingOps)) {
            m_document.applyRemote(pending.command);
            m_undo.record(pending.command);
        }
        if (m_hasPendingMergedCmd) {
            m_document.applyRemote(m_pendingMergedCmd);
        }
        clearAllRemoteGestures();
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
    // After the document, so that the canvas keeps the live ink until the finished stroke is ready.
    if (!op.userId.isEmpty() && op.userId != m_localUserId) clearRemoteGesturesFor(op.userId);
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

    QStringList staleUsers;
    for (auto it = m_remoteGestureUpdatedAt.constBegin(); it != m_remoteGestureUpdatedAt.constEnd(); ++it) {
        if (now - it.value() > RemoteGestureStaleMs) {
            staleUsers.append(it.key());
        }
    }
    for (const QString& uid : staleUsers) {
        clearRemoteGesturesFor(uid);
    }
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
