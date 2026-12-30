// Real desktop ICloudService implementation talking to Clerk OAuth + Whiteboard /v1/* REST API + presigned S3 storage.
#pragma once
#include "ClerkAuth.h"
#include "Cloud.h"
#include "CredentialStore.h"
#include "LinkStore.h"
#include "TransferManager.h"
#include <QHash>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QUrlQuery>
#include <memory>

namespace wb {

struct CloudConfig {
    QString apiBaseUrl;
    ClerkConfig clerk;
    QString linkStorePath;
    QString cacheDir;
    qint64 cacheLimitBytes = TransferManager::DefaultMaxCacheBytes;
    QString credentialTarget;
    std::optional<bool> portableOverride;

    static CloudConfig fromEnvironment();
    bool isConfigured() const { return !apiBaseUrl.isEmpty() && clerk.isValid(); }
};

class CloudService final : public ICloudService {
    Q_OBJECT
public:
    explicit CloudService(CloudConfig config = CloudConfig::fromEnvironment(), QObject* parent = nullptr);
    ~CloudService() override;

    // Account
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

    // Additional API helpers & component accessors (used by diagnostics/tests)
    void checkHealth(std::function<void(bool ok, QString version, CloudError)> cb);
    void getGroup(const QString& gid, std::function<void(CloudGroup, CloudError)> cb);

    ClerkAuth* auth() const { return m_auth.get(); }
    TransferManager* transfers() const { return m_transfers.get(); }
    LinkStore* linkStore() const { return m_links.get(); }
    CredentialStore* credentialStore() const { return m_credentials.get(); }

private:
    using JsonCallback = std::function<void(QJsonObject, int httpStatus, CloudError)>;

    void sendApiJson(const QByteArray& method, const QString& path,
                     const QUrlQuery& query, std::optional<QJsonObject> body,
                     JsonCallback cb, bool trackAsTransfer = false);
    void sendApiJsonWithToken(const QByteArray& method, const QString& path,
                              const QUrlQuery& query, std::optional<QJsonObject> body,
                              const QString& token, bool alreadyRetried,
                              JsonCallback cb, bool trackAsTransfer);

    void uploadBoardImpl(const QString& gid, const QString& existingSharedBoardId,
                         const QString& groupNameHint, QUuid localBoardId,
                         const BoardSnapshot& snap, const AssetMap& assets, const QImage& thumb,
                         std::function<void(double)> progress,
                         std::function<void(SharedBoard, CloudError)> cb);

    void uploadLiveAsset(const QString& roomCode, const AssetHash& hash, const QByteArray& data,
                         const QString& mime, std::function<void(CloudError)> cb);
    void downloadLiveAsset(const QString& roomCode, const ShareAssetMeta& meta,
                           std::function<void(QByteArray, CloudError)> cb);
    void connectLiveRoom(const QString& roomCode, AssetMap initialAssets,
                         std::function<void(std::shared_ptr<ILiveSession>, CloudError)> cb);
    QUrl liveWsUrlFor(const QString& roomCode) const;

    QString profileCachePath() const;
    void loadCachedProfile();
    void saveCachedProfile() const;
    void clearCachedProfile() const;

    static CloudError mapApiError(QNetworkReply* reply, int httpStatus, const QByteArray& body);
    static QString encodeSegment(const QString& raw);
    static QString cleanInviteCode(const QString& raw);

    CloudConfig m_config;
    QNetworkAccessManager* m_nam = nullptr;
    std::unique_ptr<CredentialStore> m_credentials;
    std::unique_ptr<ClerkAuth> m_auth;
    std::unique_ptr<LinkStore> m_links;
    std::unique_ptr<TransferManager> m_transfers;

    std::optional<CloudUser> m_currentUser;
    QHash<QString, QString> m_groupNames;
    QVector<QPointer<QNetworkReply>> m_transferApiReplies;
};

}  // namespace wb
