// Deterministic in-memory stand-in for ICloudService used by tests and UI development.
#pragma once
#include "Cloud.h"
#include <QHash>
#include <QSet>

namespace wb {

class FakeCloudService final : public ICloudService {
    Q_OBJECT
public:
    explicit FakeCloudService(QObject* parent = nullptr);

    // Test & development helpers
    void setConfigured(bool configured);
    void setOffline(bool offline);
    bool offline() const { return m_offline; }
    void simulateTokenFailure(bool fail, const QString& message = {});
    CloudUser seedUser(const QString& id, const QString& displayName, const QString& email = {},
                       const QUrl& avatarUrl = {});
    void signInAs(const QString& userId);
    CloudGroup seedGroup(const QString& name, const QString& ownerId);
    void expireInvite(const QString& code);
    void corruptStoredBoardBundle(const QString& gid, const QString& bid, const QByteArray& bytes);
    void corruptStoredBoardAsset(const QString& gid, const QString& bid, const AssetHash& hash,
                                 const QByteArray& bytes);

    // Uploads and downloads wait until released, as with a slow connection.
    void holdTransfers() { m_holdTransfers = true; }
    int heldTransfers() const { return int(m_heldTransfers.size()); }
    void releaseTransfers();
    QByteArray storedThumbnail(const QString& sharedBoardId) const { return m_boards.value(sharedBoardId).thumbnailPng; }

    void setMaxMembersPerGroup(int maxMembers) { m_maxMembersPerGroup = maxMembers; }
    void setMaxGroupsPerUser(int maxGroups) { m_maxGroupsPerUser = maxGroups; }
    void setMaxBoardsPerGroup(int maxBoards) { m_maxBoardsPerGroup = maxBoards; }
    void setMaxBoardBytes(qint64 maxBytes) { m_maxBoardBytes = maxBytes; }
    void setMaxAssetBytes(qint64 maxBytes) { m_maxAssetBytes = maxBytes; }
    void setDefaultStorageLimitBytes(qint64 maxBytes) { m_defaultStorageLimitBytes = maxBytes; }

    // ICloudService — Account
    bool configured() const override;
    bool signedIn() const override;
    std::optional<CloudUser> currentUser() const override;
    void signIn() override;
    void cancelSignIn() override;
    void signOut() override;
    void refreshProfile(std::function<void(CloudError)>) override;
    void updateDisplayName(const QString&, std::function<void(CloudError)>) override;
    void deleteAccount(std::function<void(CloudError)>) override;

    // Groups & members
    void listGroups(std::function<void(QVector<CloudGroup>, CloudError)>) override;
    void createGroup(const QString& name, std::function<void(CloudGroup, CloudError)>) override;
    void renameGroup(const QString& gid, const QString& name, std::function<void(CloudError)>) override;
    void deleteGroup(const QString& gid, std::function<void(CloudError)>) override;
    void listMembers(const QString& gid, std::function<void(QVector<GroupMember>, CloudError)>) override;
    void setMemberRole(const QString& gid, const QString& uid, GroupRole,
                       std::function<void(CloudError)>) override;
    void removeMember(const QString& gid, const QString& uid, std::function<void(CloudError)>) override;
    void leaveGroup(const QString& gid, std::function<void(CloudError)>) override;

    // Invites
    void listInvites(const QString& gid, std::function<void(QVector<GroupInvite>, CloudError)>) override;
    void createInvite(const QString& gid, int expiresInHours, int maxUses,
                      std::function<void(GroupInvite, CloudError)>) override;
    void revokeInvite(const QString& gid, const QString& code, std::function<void(CloudError)>) override;
    void joinByInvite(const QString& code, std::function<void(CloudGroup, CloudError)>) override;

    // Shared boards & multi-group links
    void listBoards(const QString& gid, BoardSort, const QString& search,
                    std::function<void(QVector<SharedBoard>, CloudError)>) override;
    void shareBoard(const QString& gid, const BoardSnapshot&, const AssetMap&, const QImage& thumb,
                    std::function<void(double)> progress,
                    std::function<void(SharedBoard, CloudError)>) override;
    void updateSharedBoard(const BoardShareLink&, const BoardSnapshot&, const AssetMap&, const QImage& thumb,
                           std::function<void(double)> progress,
                           std::function<void(SharedBoard, CloudError)>) override;
    void cancelTransfer() override;
    void openPreview(const QString& gid, const QString& bid,
                     std::function<void(double)> progress,
                     std::function<void(std::shared_ptr<IBoardSession>, SharedBoard, CloudError)>) override;
    void copyToLocal(const QString& gid, const QString& bid, IBoardLibrary&,
                     std::function<void(double)> progress,
                     std::function<void(QUuid localId, CloudError)>,
                     QUuid replaceLocalId = {}) override;
    QUuid copiedLocalBoardId(const QString& sourceKey) const override;
    void recordCopiedLocalBoard(const QString& sourceKey, QUuid localBoardId) override;
    void deleteSharedBoard(const QString& gid, const QString& bid, std::function<void(CloudError)>) override;
    QVector<BoardShareLink> linksForBoard(QUuid localBoardId) const override;

    // Likes
    void setBoardLiked(const QString& gid, const QString& bid, bool liked,
                       std::function<void(bool liked, int likeCount, CloudError)>) override;
    void listLikers(const QString& gid, const QString& bid,
                    std::function<void(QVector<BoardLiker>, CloudError)>) override;

    // Live Collaboration Rooms
    void listActiveLiveRooms(std::function<void(QVector<LiveActiveRoom>, CloudError)> cb) override;
    void createLiveRoom(const QString& title, const BoardStyle& style, bool readOnly,
                        std::optional<BoardSnapshot> seedBoard, AssetMap seedAssets,
                        std::function<void(std::shared_ptr<ILiveSession>, CloudError)> cb) override;
    void joinLiveRoom(const QString& code,
                      std::function<void(std::shared_ptr<ILiveSession>, CloudError)> cb) override;
    void endLiveRoom(const QString& code, std::function<void(CloudError)> cb) override;

    struct FakeLiveRoom;

private:
    struct MemberEntry {
        GroupRole role = GroupRole::Member;
        qint64 joinedAt = 0;
    };
    struct InviteEntry {
        GroupInvite info;
        bool revoked = false;
    };
    struct StoredBoard {
        SharedBoard meta;
        QUuid localBoardId;
        QByteArray bundleBytes;
        AssetMap assets;
        QByteArray thumbnailPng;
        QHash<QString, qint64> likers;  // userId -> likedAt ms
    };
    struct GroupEntry {
        CloudGroup info;
        QHash<QString, MemberEntry> members;
        QVector<QString> boardIds;
    };

    qint64 nextTimestamp();
    CloudError checkReady() const;
    CloudError checkMembership(const QString& gid, GroupRole minRole, GroupEntry** outGroup = nullptr);
    QString generateInviteCode() const;
    CloudGroup buildGroupView(const GroupEntry& g, const QString& uid) const;
    SharedBoard buildBoardView(const StoredBoard& b, const QString& uid) const;
    void recalcUserStorage(const QString& uid);
    void removeLinksForSharedBoard(const QString& sharedBoardId);
    void upsertLink(const BoardShareLink& link);
    Result<std::pair<BoardSnapshot, AssetMap>> decodeAndVerify(const StoredBoard& b) const;
    CloudError encodeAndCheckQuota(const BoardSnapshot& snap, const AssetMap& assets,
                                   qint64 previousBoardBytes, QByteArray& outBundle,
                                   qint64& outTotalBytes) const;

    struct HeldTransfer {
        std::function<void()> run;
        std::function<void(CloudError)> cancel;
    };
    bool m_holdTransfers = false;
    QVector<HeldTransfer> m_heldTransfers;

    bool m_configured = true;
    bool m_offline = false;
    bool m_tokenFailure = false;
    QString m_tokenFailureMessage;
    QString m_currentUserId;
    qint64 m_clock = 1'760'000'000'000LL;
    int m_nextGroupSeq = 1;
    int m_nextBoardSeq = 1;

    int m_maxMembersPerGroup = 100;
    int m_maxGroupsPerUser = 50;
    int m_maxBoardsPerGroup = 200;
    qint64 m_maxBoardBytes = 25 * 1024 * 1024;
    qint64 m_maxAssetBytes = 15 * 1024 * 1024;
    qint64 m_defaultStorageLimitBytes = 500 * 1024 * 1024;

    QHash<QString, CloudUser> m_users;
    QHash<QString, GroupEntry> m_groups;
    QHash<QString, InviteEntry> m_invites;  // normalized code -> invite
    QHash<QString, StoredBoard> m_boards;   // sharedBoardId -> board
    QHash<QUuid, QVector<BoardShareLink>> m_links;
    QHash<QString, QHash<QString, QUuid>> m_copies;  // userId -> (sourceKey -> localBoardId)
    QHash<QString, std::shared_ptr<FakeLiveRoom>> m_liveRooms;  // normalized code -> live room
    int m_maxActiveLiveRoomsPerUser = 3;
};

}  // namespace wb
