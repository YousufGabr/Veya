// "Cloud" in QML: account auth, private groups, invites, shared boards, likes, preview, and multi-group updates.
#pragma once
#include "GroupsModel.h"
#include "Services.h"
#include "SharedBoardsModel.h"
#include <QObject>
#include <QVariantList>
#include <QVariantMap>

namespace wb {

class AppController;
class BoardController;

class CloudController final : public QObject {
    Q_OBJECT
    // Account
    Q_PROPERTY(bool configured READ configured NOTIFY authChanged)
    Q_PROPERTY(bool signedIn READ signedIn NOTIFY authChanged)
    Q_PROPERTY(bool signingIn READ signingIn NOTIFY authChanged)
    Q_PROPERTY(QVariantMap user READ user NOTIFY authChanged)

    // Groups & current group
    Q_PROPERTY(wb::GroupsModel* groups READ groups CONSTANT)
    Q_PROPERTY(bool hasCurrentGroup READ hasCurrentGroup NOTIFY currentGroupChanged)
    Q_PROPERTY(QVariantMap currentGroup READ currentGroup NOTIFY currentGroupChanged)
    Q_PROPERTY(QVariantList members READ members NOTIFY membersChanged)
    Q_PROPERTY(QVariantList invites READ invites NOTIFY invitesChanged)

    // Shared boards & likes
    Q_PROPERTY(wb::SharedBoardsModel* sharedBoards READ sharedBoards CONSTANT)
    Q_PROPERTY(QString boardSort READ boardSort WRITE setBoardSort NOTIFY boardFilterChanged)
    Q_PROPERTY(QString boardSearch READ boardSearch WRITE setBoardSearch NOTIFY boardFilterChanged)
    Q_PROPERTY(QVariantList likers READ likers NOTIFY likersChanged)
    Q_PROPERTY(bool likersLoading READ likersLoading NOTIFY likersChanged)

    // Activity & transfer state
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool transferActive READ transferActive NOTIFY transferChanged)
    Q_PROPERTY(double transferProgress READ transferProgress NOTIFY transferChanged)
    Q_PROPERTY(QString transferLabel READ transferLabel NOTIFY transferChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    Q_PROPERTY(int linksRevision READ linksRevision NOTIFY linksChanged)

public:
    CloudController(Services& services, AppController& app, BoardController& board, QObject* parent = nullptr);
    ~CloudController() override = default;

    // Account getters
    bool configured() const;
    bool signedIn() const;
    bool signingIn() const { return m_signingIn; }
    QVariantMap user() const { return m_user; }

    // Groups getters
    GroupsModel* groups() { return &m_groups; }
    bool hasCurrentGroup() const { return !m_currentGroupId.isEmpty(); }
    QVariantMap currentGroup() const { return m_currentGroup; }
    QVariantList members() const { return m_members; }
    QVariantList invites() const { return m_invites; }

    // Shared boards & likes getters
    SharedBoardsModel* sharedBoards() { return &m_sharedBoards; }
    QString boardSort() const { return m_boardSort; }
    void setBoardSort(const QString& sort);
    QString boardSearch() const { return m_boardSearch; }
    void setBoardSearch(const QString& search);
    QVariantList likers() const { return m_likers; }
    bool likersLoading() const { return m_likersLoading; }

    // Transfer & error getters
    bool busy() const { return m_busy; }
    bool transferActive() const { return m_transferActive; }
    double transferProgress() const { return m_transferProgress; }
    QString transferLabel() const { return m_transferLabel; }
    QString lastError() const { return m_lastError; }
    int linksRevision() const { return m_linksRevision; }

    // Account actions
    Q_INVOKABLE void signIn();
    Q_INVOKABLE void cancelSignIn();
    Q_INVOKABLE void signOut();
    Q_INVOKABLE void refreshProfile();
    Q_INVOKABLE void updateDisplayName(const QString& name);
    Q_INVOKABLE void deleteAccount();

    // Groups & members actions
    Q_INVOKABLE void refreshGroups();
    Q_INVOKABLE void openGroup(const QString& gid);
    Q_INVOKABLE void closeGroup();
    Q_INVOKABLE void createGroup(const QString& name);
    Q_INVOKABLE void renameGroup(const QString& gid, const QString& name);
    Q_INVOKABLE void deleteGroup(const QString& gid);
    Q_INVOKABLE void leaveGroup(const QString& gid);
    Q_INVOKABLE void loadMembers(const QString& gid);
    Q_INVOKABLE void setMemberRole(const QString& gid, const QString& uid, const QString& role);
    Q_INVOKABLE void removeMember(const QString& gid, const QString& uid);

    // Invites actions
    Q_INVOKABLE void loadInvites(const QString& gid);
    Q_INVOKABLE void createInvite(const QString& gid, int expiresHours, int maxUses);
    Q_INVOKABLE void revokeInvite(const QString& gid, const QString& code);
    Q_INVOKABLE void joinByInvite(const QString& code);
    Q_INVOKABLE void handleDeepLink(const QString& url);

    // Shared boards & likes actions
    Q_INVOKABLE void refreshGroupBoards();
    Q_INVOKABLE void toggleLike(const QString& gid, const QString& bid);
    Q_INVOKABLE void loadLikers(const QString& gid, const QString& bid);
    Q_INVOKABLE void deleteSharedBoard(const QString& gid, const QString& bid);
    Q_INVOKABLE void cancelTransfer();

    // Multi-group sharing & updates
    Q_INVOKABLE QVariantList linksForBoard(const QString& localBoardId) const;
    Q_INVOKABLE void shareLocalBoard(const QString& localBoardId, const QStringList& groupIds);
    Q_INVOKABLE void updateSharedBoards(const QString& localBoardId, const QStringList& groupIds);

    // Preview & copy
    Q_INVOKABLE void openPreview(const QString& gid, const QString& bid);
    Q_INVOKABLE void copyPreviewToLocal();
    Q_INVOKABLE void copySharedBoard(const QString& gid, const QString& bid);

    // UI helpers
    Q_INVOKABLE void copyToClipboard(const QString& text) const;
    Q_INVOKABLE static QString formatBytes(qint64 bytes);
    Q_INVOKABLE static QString formatDate(qint64 ms);
    Q_INVOKABLE static QString initials(const QString& name);

signals:
    void authChanged();
    void currentGroupChanged();
    void membersChanged();
    void invitesChanged();
    void boardFilterChanged();
    void likersChanged();
    void busyChanged();
    void transferChanged();
    void lastErrorChanged();
    void linksChanged();
    void groupCreated(QString groupId);
    void groupJoined(QString groupId);
    void inviteCreated(QString code, QString joinUrl);
    void shareFinished(bool ok);
    void boardCopied(QString localBoardId);
    void accountDeleted();

private:
    struct ExtractedBoard {
        BoardSnapshot snapshot;
        AssetMap assets;
        QImage thumbnail;
        QString error;
    };

    void onAuthChanged();
    void syncUser();
    void setBusy(bool busy);
    void setTransfer(bool active, double progress = 0.0, const QString& label = {});
    void reportError(const CloudError& err);
    void clearError();
    BoardSort sortEnum() const;
    qint64 localBoardModified(QUuid id) const;
    ExtractedBoard extractLocalBoard(QUuid localId);
    void runUploadQueue(QUuid localId, BoardSnapshot snap, AssetMap assets, QImage thumb,
                        QStringList groupIds, bool updateOnly);

    Services& m_services;
    ICloudService* m_cloud = nullptr;
    AppController& m_app;
    BoardController& m_board;

    bool m_signingIn = false;
    bool m_wasSignedIn = false;
    QVariantMap m_user;

    GroupsModel m_groups;
    QString m_currentGroupId;
    QVariantMap m_currentGroup;
    QVariantList m_members;
    QVariantList m_invites;

    SharedBoardsModel m_sharedBoards;
    QString m_boardSort = QStringLiteral("updated");
    QString m_boardSearch;
    QVariantList m_likers;
    bool m_likersLoading = false;

    bool m_busy = false;
    bool m_transferActive = false;
    bool m_transferCancelled = false;
    double m_transferProgress = 0.0;
    QString m_transferLabel;
    QString m_lastError;
    int m_linksRevision = 0;
};

}  // namespace wb
