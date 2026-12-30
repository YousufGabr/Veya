// Writable in-memory ILiveSession bridging Document, LiveUndoStack, asset store, and a live transport.
#pragma once
#include "Cloud.h"
#include "CollabCodec.h"
#include "LiveMotion.h"
#include "LiveUndo.h"
#include <QElapsedTimer>
#include <QHash>
#include <QPointer>
#include <QTimer>
#include <memory>

namespace wb {

// Extended asset store used by LiveSession (implemented by LiveAssetStore in src/cloud and FakeLiveAssetStore in fakes).
class ILiveAssetStore : public QObject, public IAssetStore {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual void registerRemoteAssets(const QVector<ShareAssetMeta>& assets) = 0;
    virtual void onRemoteAssetCommitted(const ShareAssetMeta& asset) { registerRemoteAssets({asset}); }
    virtual void fetchAllMissing(std::function<void(CloudError)> cb) = 0;
    virtual AssetMap allLoadedAssets() const = 0;
    virtual QVector<ShareAssetMeta> takeNewlyAddedMetas() = 0;

signals:
    void assetReady(wb::AssetHash hash);
    void assetUploadFailed(QString message);
};

// Abstract transport plugged into LiveSession (implemented by LiveClient in src/cloud and FakeLiveTransport in fakes).
class ILiveTransport : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual void sendOp(const LiveOp& op) = 0;
    virtual void sendCursor(QPointF boardPos, ToolId tool) = 0;
    virtual void sendLiveInk(const LiveInkChunk& chunk) { Q_UNUSED(chunk); }
    virtual void sendLivePreview(const LivePreviewUpdate& preview) { Q_UNUSED(preview); }
    virtual void setZoomHint(double zoom) { Q_UNUSED(zoom); }
    virtual void sendLockAcquire(ObjectId id) = 0;
    virtual void sendLockRelease(ObjectId id) = 0;
    virtual void sendHostControl(LiveHostAction action, std::optional<bool> value = std::nullopt,
                                 const QString& userId = {}) = 0;
    virtual void disconnectTransport() = 0;

signals:
    void connectionStateChanged(wb::LiveConnectionState state);
    void serverMessageReceived(const wb::LiveServerMsg& msg);
    void closedWithError(int closeCode, QString reason);
};

class LiveSession final : public ILiveSession {
    Q_OBJECT
public:
    explicit LiveSession(std::shared_ptr<ILiveAssetStore> assetStore,
                         std::shared_ptr<ILiveTransport> transport,
                         QVector<PenProfile> initialPens = {},
                         QObject* parent = nullptr);
    ~LiveSession() override;

    // Apply an initial welcome message before handing the session to UI.
    void applyServerMessage(const LiveServerMsg& msg);
    void setConnectionState(LiveConnectionState state);

    // IBoardSession
    QUuid boardId() const override;
    bool readOnly() const override;
    Document& document() override;
    IAssetStore& assets() override;
    QString title() const override;
    QVector<PenProfile> pens() const override;
    void setPens(QVector<PenProfile>) override;
    Viewport viewport() const override;
    void setViewport(Viewport) override;
    void setThumbnail(const QImage&) override;
    BoardSnapshot snapshot() const override;
    SaveState saveState() const override;
    QString saveError() const override;
    bool saveCopyTo(const QString& path) override;
    bool flush(int timeoutMs) override;

    // ILiveSession
    LiveRoomInfo roomInfo() const override;
    LiveConnectionState connectionState() const override;
    QString localUserId() const override;
    bool isHost() const override;
    bool isEnded() const override;
    QVector<LivePeer> peers() const override;
    QVector<LiveCursor> remoteCursors() const override;
    bool canEdit(const QString& userId) const override;
    QVector<LiveBannedUser> bannedUsers() const override;
    QVector<LiveLockState> locks() const override;
    std::optional<LiveLockState> lockFor(ObjectId id) const override;
    bool isLockedByOther(ObjectId id) const override;
    QSet<ObjectId> lockedByOthers() const override;

    void setRoomTitle(const QString& title) override;
    void sendCursor(QPointF boardPos, ToolId tool) override;
    void sendLiveInk(const LiveInk& ink) override;
    void clearLiveInk() override;
    void sendLivePreview(const QVector<ObjectPtr>& objects) override;
    void sendLiveLift(const QSet<ObjectId>& ids, const QTransform& transform) override;
    void acquireLock(ObjectId id) override;
    void releaseLock(ObjectId id) override;
    void setReadOnly(bool readOnly) override;
    void setLocked(bool locked) override;
    void setPeerReadOnly(const QString& userId, bool readOnly) override;
    void kickPeer(const QString& userId) override;
    void banPeer(const QString& userId) override;
    void unbanUser(const QString& userId) override;
    void endRoom() override;
    void leaveRoom() override;

    bool canLiveUndo() const override;
    bool canLiveRedo() const override;
    QString liveUndoLabel() const override;
    QString liveUndo() override;
    QString liveRedo() override;

    void ensureAllAssetsLoaded(std::function<void(CloudError)> cb) override;
    void copyToLocal(IBoardLibrary& library, const QImage& thumbnail,
                     std::function<void(QUuid localId, CloudError)> cb,
                     QUuid replaceLocalId = {}) override;

private:
    void onLocalDocumentChanged(const Command& delta);
    void sendCommandOpNow(const Command& delta, const QVector<ShareAssetMeta>& addedAssets);
    void flushPendingMergedOp();
    void flushPendingLiveInk();
    void flushPendingPreview();
    void clearRemoteGesturesFor(const QString& userId);
    void clearAllRemoteGestures();
    void playMotion();
    bool hasOtherPeers() const { return m_peers.size() > 1; }
    void handleWelcome(const LiveWelcomeMsg& msg);
    void handleRemoteOp(const LiveOp& op);
    void handleClosedWithError(int closeCode, const QString& reason);
    void pruneExpiredLocks();
    void renewHeldLocks();
    QString nextClientOpId() const;

    QUuid m_boardId;
    QVector<PenProfile> m_pens;
    Viewport m_viewport;
    Document m_document;
    LiveUndoStack m_undo;

    std::shared_ptr<ILiveAssetStore> m_assetStore;
    std::shared_ptr<ILiveTransport> m_transport;

    LiveRoomInfo m_info;
    LiveConnectionState m_connectionState = LiveConnectionState::Connecting;
    QString m_localUserId;
    qint64 m_lastSeq = 0;

    QHash<QString, LivePeer> m_peers;
    QVector<LiveBannedUser> m_banned;
    QHash<ObjectId, LiveLockState> m_locks;
    QSet<ObjectId> m_heldLocks;
    struct PendingOp {
        QString clientOpId;
        Command command;
    };
    QVector<PendingOp> m_pendingOps;
    QVector<QPair<QString, QString>> m_pendingOpPrevTitles;
    QTimer m_lockRenewTimer;
    QTimer m_lockPruneTimer;

    // Outgoing live ink throttling (~50 ms; each chunk replaces the part of the stroke that still changed)
    QElapsedTimer m_liveInkElapsed;
    QTimer m_liveInkTimer;
    bool m_localInkActive = false;
    bool m_localInkResetPending = false;
    bool m_hasPendingLocalInk = false;
    qsizetype m_localInkSentStable = 0;   // the others have these points for good
    qsizetype m_localInkSentPoints = 0;
    LiveInk m_pendingLocalInk;

    // Outgoing live preview/lift throttling (~50 ms)
    QElapsedTimer m_livePreviewElapsed;
    QTimer m_livePreviewTimer;
    bool m_localPreviewActive = false;
    bool m_hasPendingPreview = false;
    LivePreviewUpdate m_pendingPreview;

    // Mergeable op coalescing (~150 ms for rapid typing)
    QTimer m_opCoalesceTimer;
    bool m_hasPendingMergedCmd = false;
    Command m_pendingMergedCmd;

    // What the others do, played at screen rate. The timer only runs while something moves.
    LiveMotion m_motion;
    QElapsedTimer m_motionClock;
    QTimer m_motionTimer;

    // Staleness safety cleanup of remote gestures
    QHash<QString, qint64> m_remoteGestureUpdatedAt;
};

}  // namespace wb
