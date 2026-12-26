// Minimal placeholder until P15 implements the real cloud client.
#include "Services.h"

namespace wb {
namespace {

class UnconfiguredCloudService final : public ICloudService {
public:
    bool configured() const override { return false; }
    bool signedIn() const override { return false; }
    std::optional<CloudUser> currentUser() const override { return std::nullopt; }
    void signIn() override {}
    void cancelSignIn() override {}
    void signOut() override {}
    void refreshProfile(std::function<void(CloudError)> cb) override { fail(cb); }
    void updateDisplayName(const QString&, std::function<void(CloudError)> cb) override { fail(cb); }
    void deleteAccount(std::function<void(CloudError)> cb) override { fail(cb); }

    void listGroups(std::function<void(QVector<CloudGroup>, CloudError)> cb) override { failList(cb); }
    void createGroup(const QString&, std::function<void(CloudGroup, CloudError)> cb) override { failVal(cb); }
    void renameGroup(const QString&, const QString&, std::function<void(CloudError)> cb) override { fail(cb); }
    void deleteGroup(const QString&, std::function<void(CloudError)> cb) override { fail(cb); }
    void listMembers(const QString&, std::function<void(QVector<GroupMember>, CloudError)> cb) override { failList(cb); }
    void setMemberRole(const QString&, const QString&, GroupRole, std::function<void(CloudError)> cb) override { fail(cb); }
    void removeMember(const QString&, const QString&, std::function<void(CloudError)> cb) override { fail(cb); }
    void leaveGroup(const QString&, std::function<void(CloudError)> cb) override { fail(cb); }

    void listInvites(const QString&, std::function<void(QVector<GroupInvite>, CloudError)> cb) override { failList(cb); }
    void createInvite(const QString&, int, int, std::function<void(GroupInvite, CloudError)> cb) override { failVal(cb); }
    void revokeInvite(const QString&, const QString&, std::function<void(CloudError)> cb) override { fail(cb); }
    void joinByInvite(const QString&, std::function<void(CloudGroup, CloudError)> cb) override { failVal(cb); }

    void listBoards(const QString&, BoardSort, const QString&,
                    std::function<void(QVector<SharedBoard>, CloudError)> cb) override { failList(cb); }
    void shareBoard(const QString&, const BoardSnapshot&, const AssetMap&, const QImage&,
                    std::function<void(double)>,
                    std::function<void(SharedBoard, CloudError)> cb) override { failVal(cb); }
    void updateSharedBoard(const BoardShareLink&, const BoardSnapshot&, const AssetMap&, const QImage&,
                           std::function<void(double)>,
                           std::function<void(SharedBoard, CloudError)> cb) override { failVal(cb); }
    void cancelTransfer() override {}
    void openPreview(const QString&, const QString&,
                     std::function<void(double)>,
                     std::function<void(std::shared_ptr<IBoardSession>, SharedBoard, CloudError)> cb) override {
        if (cb) cb(nullptr, {}, err());
    }
    void copyToLocal(const QString&, const QString&, IBoardLibrary&,
                     std::function<void(double)>,
                     std::function<void(QUuid, CloudError)> cb) override {
        if (cb) cb({}, err());
    }
    void deleteSharedBoard(const QString&, const QString&, std::function<void(CloudError)> cb) override { fail(cb); }
    QVector<BoardShareLink> linksForBoard(QUuid) const override { return {}; }

    void setBoardLiked(const QString&, const QString&, bool,
                       std::function<void(bool, int, CloudError)> cb) override {
        if (cb) cb(false, 0, err());
    }
    void listLikers(const QString&, const QString&,
                    std::function<void(QVector<BoardLiker>, CloudError)> cb) override { failList(cb); }

private:
    static CloudError err() {
        return {CloudErrorCode::Offline, QStringLiteral("Online features are not configured in this build.")};
    }
    static void fail(const std::function<void(CloudError)>& cb) {
        if (cb) cb(err());
    }
    template <class T> static void failList(const std::function<void(QVector<T>, CloudError)>& cb) {
        if (cb) cb({}, err());
    }
    template <class T> static void failVal(const std::function<void(T, CloudError)>& cb) {
        if (cb) cb({}, err());
    }
};

}  // namespace

void installCloud(Services& s) {
    s.cloud = s.make<UnconfiguredCloudService>();
}

}  // namespace wb
