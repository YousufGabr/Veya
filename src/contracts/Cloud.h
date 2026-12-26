// Implemented by module "cloud" (P13 fake, P15 real).
#pragma once
#include "Storage.h"
#include <QImage>
#include <QObject>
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
                             std::function<void(QUuid localId, CloudError)>) = 0;
    virtual void deleteSharedBoard(const QString& gid, const QString& bid, std::function<void(CloudError)>) = 0;
    virtual QVector<BoardShareLink> linksForBoard(QUuid localBoardId) const = 0;

    // Likes
    virtual void setBoardLiked(const QString& gid, const QString& bid, bool liked,
                               std::function<void(bool liked, int likeCount, CloudError)>) = 0;
    virtual void listLikers(const QString& gid, const QString& bid,
                            std::function<void(QVector<BoardLiker>, CloudError)>) = 0;

signals:
    void authChanged();
    void signInFailed(wb::CloudError error);
    void linksChanged(QUuid localBoardId);
};

}  // namespace wb
