// Implemented by module "cloud" (P13 fake, P15 real).
#pragma once
#include "Ink.h"
#include "Storage.h"
#include <QImage>
#include <QObject>
#include <QTransform>
#include <QUrl>
#include <functional>
#include <memory>
#include <optional>

namespace wb {

enum class GroupRole : quint8 { Member = 0, Admin = 1, Owner = 2 };
enum class BoardSort : quint8 { Updated = 0, Likes = 1, Name = 2 };
enum class CloudErrorCode : quint8 {
    None,
    Offline,
    Unauthorized,
    Forbidden,
    NotFound,
    Conflict,
    QuotaExceeded,
    TooLarge,
    InvalidData,
    RateLimited,
    Cancelled,
    ServerError
};

struct CloudError {
    CloudErrorCode code = CloudErrorCode::None;
    QString message;
    explicit operator bool() const { return code != CloudErrorCode::None; }
};

struct CloudUser {
    QString id;
    QString displayName;
    QString email;
    QUrl avatarUrl;
    qint64 storageUsedBytes = 0;
    qint64 storageLimitBytes = 0;
    qint64 maxBoardBytes = 0;
};

struct CloudGroup {
    QString id;
    QString name;
    QString ownerId;
    GroupRole myRole = GroupRole::Member;
    int memberCount = 0;
    int boardCount = 0;
    qint64 createdAt = 0;
    qint64 updatedAt = 0;
};

struct GroupMember {
    QString userId;
    QString displayName;
    QUrl avatarUrl;
    GroupRole role = GroupRole::Member;
    qint64 joinedAt = 0;
};

struct GroupInvite {
    QString code;
    QString groupId;
    QString joinUrl;
    qint64 expiresAt = 0;
    int maxUses = 0;
    int usedCount = 0;
};

struct SharedBoard {
    QString id;
    QString groupId;
    QString ownerId;
    QString ownerName;
    QString sourceBoardId;
    QString title;
    QUrl ownerAvatarUrl;
    QUrl thumbnailUrl;
    int version = 1;
    int likeCount = 0;
    qint64 sizeBytes = 0;
    qint64 createdAt = 0;
    qint64 updatedAt = 0;
    bool likedByMe = false;
};

struct BoardLiker {
    QString userId;
    QString displayName;
    QUrl avatarUrl;
    qint64 likedAt = 0;
};

struct BoardShareLink {
    QUuid localBoardId;
    QString groupId;
    QString groupName;
    QString sharedBoardId;
    int version = 1;
    qint64 uploadedModified = 0;  // compared against local BoardInfo::modified
    QString uploadedTitle;        // renaming does not count as modified; empty in links from older versions
    QByteArray uploadedHash;      // 32-byte SHA-256 content hash; empty in links from older versions
    bool operator==(const BoardShareLink&) const = default;
    // Whether the local board is no longer the uploaded one. A restored backup is older, but differs as well.
    bool isOutdated(qint64 modified, const QString& title, const QByteArray& contentHash = {}) const {
        if (!uploadedHash.isEmpty() && !contentHash.isEmpty()) {
            return contentHash != uploadedHash;
        }
        return modified != uploadedModified || (!uploadedTitle.isEmpty() && title != uploadedTitle);
    }
};

struct ShareAssetMeta {
    AssetHash hash;
    QString mime;
    qint64 size = 0;
    bool operator==(const ShareAssetMeta&) const = default;
};

struct ShareBundle {
    BoardSnapshot snapshot;
    QVector<ShareAssetMeta> assets;
};

// ---- Live Collaboration Rooms (P17+) ----
enum class LiveConnectionState : quint8 {
    Disconnected = 0,
    Connecting = 1,
    Connected = 2,
    Reconnecting = 3,
    Ended = 4
};

struct LiveActiveRoom {
    QString code;
    QString title;
    bool readOnly = true;
    qint64 createdAt = 0;
    qint64 expiresAt = 0;
    bool operator==(const LiveActiveRoom&) const = default;
};

struct LiveRoomInfo {
    QString code;
    QString hostUserId;
    QString title;
    bool readOnly = true;
    bool locked = false;
    bool ended = false;
    qint64 createdAt = 0;
    qint64 expiresAt = 0;
    qint64 assetGraceUntil = 0;
    bool operator==(const LiveRoomInfo&) const = default;
};

// What the host set for one person. Room: nothing, the room's view-only setting applies.
enum class LiveAccess : quint8 { Room, Edit, View };

struct LivePeer {
    QString userId;
    QString displayName;
    QUrl avatarUrl;
    QRgb color = 0xff2563eb;
    bool isHost = false;
    LiveAccess access = LiveAccess::Room;
    bool operator==(const LivePeer&) const = default;
};

struct LiveBannedUser {
    QString userId;
    QString displayName;
    bool operator==(const LiveBannedUser&) const = default;
};

struct LiveCursor {
    QString userId;
    QPointF boardPos;
    ToolId tool = ToolId::Select;
    QVector<QPointF> path;
    bool operator==(const LiveCursor&) const = default;
};

struct LiveInkChunk {
    QString userId;
    bool done = false;
    bool reset = false;
    QPointF origin;
    Texture texture = Texture::Pen;
    QRgb color = 0xff000000;
    float thickness = 3.f;
    QVector<InkPoint> points;
    int from = -1;             // index of the first point; replaces everything from there on. -1: add at the end
    int stablePoints = 0;
    bool operator==(const LiveInkChunk&) const = default;
};

enum class LivePreviewKind : quint8 { Clear = 0, Objects = 1, Lift = 2 };

struct LivePreviewUpdate {
    QString userId;
    LivePreviewKind kind = LivePreviewKind::Clear;
    QVector<QByteArray> objectCbors;
    QVector<ObjectId> ids;
    QTransform transform;
    bool operator==(const LivePreviewUpdate&) const = default;
};

struct LiveLockState {
    ObjectId objectId;
    QString ownerUserId;
    QString ownerName;
    bool granted = false;
    qint64 expiresAt = 0;
    bool operator==(const LiveLockState&) const = default;
};

struct LiveObjectBlob {
    ObjectId id;
    QByteArray cbor;
    bool operator==(const LiveObjectBlob&) const = default;
};

struct LiveChangeBlob {
    ObjectId id;
    std::optional<QByteArray> cbor;  // std::nullopt = delete
    bool operator==(const LiveChangeBlob&) const = default;
};

struct LiveOp {
    qint64 seq = 0;
    QString clientOpId;
    QString userId;
    QVector<LiveChangeBlob> changes;
    std::optional<QByteArray> styleCbor;
    std::optional<QString> title;
    QVector<ShareAssetMeta> addedAssets;
    bool operator==(const LiveOp&) const = default;
};

class ILiveSession : public IBoardSession {
    Q_OBJECT
public:
    using IBoardSession::IBoardSession;

    virtual LiveRoomInfo roomInfo() const = 0;
    virtual LiveConnectionState connectionState() const = 0;
    virtual QString localUserId() const = 0;
    virtual bool isHost() const = 0;
    virtual bool isEnded() const = 0;
    virtual QVector<LivePeer> peers() const = 0;
    virtual bool canEdit(const QString& userId) const = 0;   // the host, the person's own setting, or the room's
    virtual QVector<LiveCursor> remoteCursors() const = 0;
    virtual QVector<LiveBannedUser> bannedUsers() const = 0;  // empty unless this user is the host
    virtual QVector<LiveLockState> locks() const = 0;
    virtual std::optional<LiveLockState> lockFor(ObjectId id) const = 0;
    virtual bool isLockedByOther(ObjectId id) const = 0;
    virtual QSet<ObjectId> lockedByOthers() const = 0;

    virtual void setRoomTitle(const QString& title) = 0;
    virtual void sendCursor(QPointF boardPos, ToolId tool) = 0;
    virtual void sendLiveInk(const LiveInk& ink) { Q_UNUSED(ink); }
    virtual void clearLiveInk() {}
    virtual void sendLivePreview(const QVector<ObjectPtr>& objects) { Q_UNUSED(objects); }
    virtual void sendLiveLift(const QSet<ObjectId>& ids, const QTransform& transform) {
        Q_UNUSED(ids);
        Q_UNUSED(transform);
    }
    virtual void acquireLock(ObjectId id) = 0;
    virtual void releaseLock(ObjectId id) = 0;
    virtual void setReadOnly(bool readOnly) = 0;        // everybody without a setting of their own
    virtual void setPeerReadOnly(const QString& userId, bool readOnly) = 0;
    virtual void setLocked(bool locked) = 0;
    virtual void kickPeer(const QString& userId) = 0;   // may join again
    virtual void banPeer(const QString& userId) = 0;    // may not, until unbanned
    virtual void unbanUser(const QString& userId) = 0;
    virtual void endRoom() = 0;
    virtual void leaveRoom() = 0;

    virtual bool canLiveUndo() const = 0;
    virtual bool canLiveRedo() const = 0;
    virtual QString liveUndoLabel() const = 0;
    virtual QString liveUndo() = 0;
    virtual QString liveRedo() = 0;

    virtual void ensureAllAssetsLoaded(std::function<void(CloudError)> cb) = 0;
    virtual void copyToLocal(IBoardLibrary& library, const QImage& thumbnail,
                             std::function<void(QUuid localId, CloudError)> cb,
                             QUuid replaceLocalId = {}) = 0;

signals:
    void connectionStateChanged();
    void roomInfoChanged();
    void peersChanged();
    void cursorsChanged();
    void bannedUsersChanged();
    void remoteLiveInkChanged(const QString& userId, const std::optional<wb::LiveInk>& ink);
    void remotePreviewChanged(const QString& userId, const QVector<wb::ObjectPtr>& objects);
    void remoteLiftChanged(const QString& userId, const QSet<wb::ObjectId>& ids, const QTransform& transform);
    void locksChanged();
    void liveHistoryChanged();
    void roomEnded(QString reason, qint64 assetGraceUntil);
    void kicked(QString reason);
    void replacedByOtherDevice();
    void notice(QString message);
    void assetLoaded(wb::AssetHash hash);
};

class ICloudService : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    // Account
    virtual bool configured() const = 0;          // false if API URL / Clerk ID unset
    virtual bool signedIn() const = 0;
    virtual std::optional<CloudUser> currentUser() const = 0;
    virtual void signIn() = 0;                    // launches Clerk PKCE browser flow
    virtual void cancelSignIn() = 0;
    virtual void signOut() = 0;
    virtual void refreshProfile(std::function<void(CloudError)>) = 0;
    virtual void updateDisplayName(const QString&, std::function<void(CloudError)>) = 0;
    virtual void deleteAccount(std::function<void(CloudError)>) = 0;

    // Groups & members
    virtual void listGroups(std::function<void(QVector<CloudGroup>, CloudError)>) = 0;
    virtual void createGroup(const QString& name, std::function<void(CloudGroup, CloudError)>) = 0;
    virtual void renameGroup(const QString& gid, const QString& name, std::function<void(CloudError)>) = 0;
    virtual void deleteGroup(const QString& gid, std::function<void(CloudError)>) = 0;
    virtual void listMembers(const QString& gid, std::function<void(QVector<GroupMember>, CloudError)>) = 0;
    virtual void setMemberRole(const QString& gid, const QString& uid, GroupRole,
                               std::function<void(CloudError)>) = 0;
    virtual void removeMember(const QString& gid, const QString& uid, std::function<void(CloudError)>) = 0;
    virtual void leaveGroup(const QString& gid, std::function<void(CloudError)>) = 0;

    // Invites
    virtual void listInvites(const QString& gid, std::function<void(QVector<GroupInvite>, CloudError)>) = 0;
    virtual void createInvite(const QString& gid, int expiresInHours, int maxUses,
                              std::function<void(GroupInvite, CloudError)>) = 0;
    virtual void revokeInvite(const QString& gid, const QString& code, std::function<void(CloudError)>) = 0;
    virtual void joinByInvite(const QString& code, std::function<void(CloudGroup, CloudError)>) = 0;

    // Shared boards & multi-group links
    virtual void listBoards(const QString& gid, BoardSort, const QString& search,
                            std::function<void(QVector<SharedBoard>, CloudError)>) = 0;
    virtual void shareBoard(const QString& gid, const BoardSnapshot&, const AssetMap&, const QImage& thumb,
                            std::function<void(double)> progress,
                            std::function<void(SharedBoard, CloudError)>) = 0;
    virtual void updateSharedBoard(const BoardShareLink&, const BoardSnapshot&, const AssetMap&, const QImage& thumb,
                                   std::function<void(double)> progress,
                                   std::function<void(SharedBoard, CloudError)>) = 0;
    virtual void cancelTransfer() = 0;
    virtual void openPreview(const QString& gid, const QString& bid,
                             std::function<void(double)> progress,
                             std::function<void(std::shared_ptr<IBoardSession>, SharedBoard, CloudError)>) = 0;
    // The copy keeps the background, but gets the default pens of this user.
    virtual void copyToLocal(const QString& gid, const QString& bid, IBoardLibrary&,
                             std::function<void(double)> progress,
                             std::function<void(QUuid localId, CloudError)>,
                             QUuid replaceLocalId = {}) = 0;
    virtual QUuid copiedLocalBoardId(const QString& sourceKey) const { Q_UNUSED(sourceKey); return {}; }
    virtual void recordCopiedLocalBoard(const QString& sourceKey, QUuid localBoardId) {
        Q_UNUSED(sourceKey);
        Q_UNUSED(localBoardId);
    }
    virtual void deleteSharedBoard(const QString& gid, const QString& bid, std::function<void(CloudError)>) = 0;
    virtual QVector<BoardShareLink> linksForBoard(QUuid localBoardId) const = 0;

    // Likes
    virtual void setBoardLiked(const QString& gid, const QString& bid, bool liked,
                               std::function<void(bool liked, int likeCount, CloudError)>) = 0;
    virtual void listLikers(const QString& gid, const QString& bid,
                            std::function<void(QVector<BoardLiker>, CloudError)>) = 0;

    // Live Collaboration Rooms
    virtual void listActiveLiveRooms(std::function<void(QVector<LiveActiveRoom>, CloudError)> cb) = 0;
    virtual void createLiveRoom(const QString& title, const BoardStyle& style, bool readOnly,
                                std::optional<BoardSnapshot> seedBoard, AssetMap seedAssets,
                                std::function<void(std::shared_ptr<ILiveSession>, CloudError)> cb) = 0;
    virtual void joinLiveRoom(const QString& code,
                              std::function<void(std::shared_ptr<ILiveSession>, CloudError)> cb) = 0;
    virtual void endLiveRoom(const QString& code, std::function<void(CloudError)> cb) = 0;

signals:
    void authChanged();
    void signInFailed(wb::CloudError error);
    void linksChanged(QUuid localBoardId);
};

}  // namespace wb
