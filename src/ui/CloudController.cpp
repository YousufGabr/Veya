#include "CloudController.h"
#include "AppController.h"
#include "BoardController.h"
#include "BoardsModel.h"
#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>
#include <QLocale>
#include <QPointer>
#include <QTimer>
#include <algorithm>

namespace wb {
namespace {

AssetMap collectAssets(const QVector<ObjectPtr>& objects, const IAssetStore& store) {
    AssetMap out;
    for (const ObjectPtr& o : objects) {
        if (!o) continue;
        AssetHash h;
        if (const auto* img = o->as<ImageData>()) h = img->asset;
        else if (const auto* pdf = o->as<PdfPageData>()) h = pdf->asset;
        if (h.isEmpty() || out.contains(h)) continue;
        const QByteArray data = store.get(h);
        if (!data.isEmpty()) out.insert(h, {data, store.mime(h)});
    }
    return out;
}

QString extractInviteCode(const QString& raw) {
    return raw.trimmed();
}

}  // namespace

CloudController::CloudController(Services& services, AppController& app, BoardController& board, QObject* parent)
    : QObject(parent), m_services(services), m_cloud(services.cloud), m_app(app), m_board(board) {
    syncUser();
    m_wasSignedIn = signedIn();
    if (m_cloud) {
        connect(m_cloud, &ICloudService::authChanged, this, &CloudController::onAuthChanged);
        connect(m_cloud, &ICloudService::signInFailed, this, [this](CloudError err) {
            if (m_signingIn) {
                m_signingIn = false;
                emit authChanged();
            }
            reportError(err);
        });
        connect(m_cloud, &ICloudService::linksChanged, this, [this](QUuid) {
            ++m_linksRevision;
            emit linksChanged();
        });
        if (signedIn()) {
            // Silently hydrate profile in the background (no toast on offline startup).
            QPointer<CloudController> self(this);
            QTimer::singleShot(0, this, [self]() {
                if (!self || !self->m_cloud || !self->signedIn()) return;
                self->m_cloud->refreshProfile([self](CloudError err) {
                    if (!self || err) return;
                    self->syncUser();
                    emit self->authChanged();
                });
            });
        }
    }
}

bool CloudController::configured() const { return m_cloud && m_cloud->configured(); }
bool CloudController::signedIn() const { return m_cloud && m_cloud->signedIn(); }

void CloudController::syncUser() {
    if (!m_cloud || !m_cloud->signedIn()) {
        m_user.clear();
        return;
    }
    const auto u = m_cloud->currentUser();
    if (!u) {
        m_user.clear();
        return;
    }
    m_user = {
        {QStringLiteral("id"), u->id},
        {QStringLiteral("displayName"), u->displayName},
        {QStringLiteral("email"), u->email},
        {QStringLiteral("avatarUrl"), u->avatarUrl.toString()},
        {QStringLiteral("storageUsedBytes"), u->storageUsedBytes},
        {QStringLiteral("storageLimitBytes"), u->storageLimitBytes},
        {QStringLiteral("maxBoardBytes"), u->maxBoardBytes}
    };
}

void CloudController::onAuthChanged() {
    const bool nowSignedIn = signedIn();
    const bool becameSignedIn = !m_wasSignedIn && nowSignedIn;
    m_wasSignedIn = nowSignedIn;
    m_signingIn = false;
    syncUser();
    if (!nowSignedIn) {
        m_groups.clear();
        m_currentGroupId.clear();
        m_currentGroup.clear();
        m_members.clear();
        m_invites.clear();
        m_sharedBoards.clear();
        m_likers.clear();
        m_likersLoading = false;
        emit currentGroupChanged();
        emit membersChanged();
        emit invitesChanged();
        emit likersChanged();
    }
    emit authChanged();
    ++m_linksRevision;
    emit linksChanged();
    if (becameSignedIn) {
        refreshGroups();
    }
}

void CloudController::setBusy(bool b) {
    if (m_busy == b) return;
    m_busy = b;
    emit busyChanged();
}

void CloudController::beginTransfer(const QString& kind, const QString& boardId, const QString& label) {
    ++m_transferRun;
    m_transferKind = kind;
    m_transferBoardId = boardId;
    setTransfer(true, 0.0, label);
}

void CloudController::setTransfer(bool active, double progress, const QString& label) {
    m_transferActive = active;
    if (!active) {
        m_transferKind.clear();
        m_transferBoardId.clear();
    }
    m_transferProgress = std::clamp(progress, 0.0, 1.0);
    m_transferLabel = label;
    emit transferChanged();
}

void CloudController::reportError(const CloudError& err) {
    if (!err) return;
    const QString msg = err.message.isEmpty() ? tr("Something went wrong. Please try again.") : err.message;
    m_lastError = msg;
    emit lastErrorChanged();
    if (err.code != CloudErrorCode::Cancelled) {
        m_app.say(msg);
    }
}

void CloudController::clearError() {
    if (m_lastError.isEmpty()) return;
    m_lastError.clear();
    emit lastErrorChanged();
}

void CloudController::setBoardsLoading(bool l) {
    if (m_boardsLoading == l) return;
    m_boardsLoading = l;
    emit boardsLoadingChanged();
}

BoardSort CloudController::sortEnum() const {
    if (m_boardSort == u"likes") return BoardSort::Likes;
    if (m_boardSort == u"name") return BoardSort::Name;
    return BoardSort::Updated;
}

// ---- Account

void CloudController::signIn() {
    if (!m_cloud || !m_cloud->configured()) return;
    clearError();
    m_signingIn = true;
    emit authChanged();
    m_cloud->signIn();
    // Synchronous stand-ins may have already flipped signedIn() inside signIn()
    if (m_cloud->signedIn() && m_signingIn) {
        m_signingIn = false;
        syncUser();
        emit authChanged();
    }
    if (signedIn()) {
        refreshGroups();
    }
}

void CloudController::cancelSignIn() {
    if (!m_cloud) return;
    m_cloud->cancelSignIn();
    if (m_signingIn) {
        m_signingIn = false;
        emit authChanged();
    }
}

void CloudController::signOut() {
    if (!m_cloud) return;
    m_cloud->signOut();
    m_app.say(tr("Signed out."));
}

void CloudController::refreshProfile() {
    if (!m_cloud || !signedIn()) return;
    QPointer<CloudController> self(this);
    m_cloud->refreshProfile([self](CloudError err) {
        if (!self) return;
        if (err) { self->reportError(err); return; }
        self->syncUser();
        emit self->authChanged();
    });
}

void CloudController::updateDisplayName(const QString& name) {
    if (!m_cloud || !signedIn()) return;
    const QString clean = name.trimmed();
    if (clean.isEmpty()) return;
    setBusy(true);
    QPointer<CloudController> self(this);
    m_cloud->updateDisplayName(clean, [self](CloudError err) {
        if (!self) return;
        self->setBusy(false);
        if (err) { self->reportError(err); return; }
        self->syncUser();
        emit self->authChanged();
        self->m_app.say(tr("Display name updated."));
    });
}

void CloudController::deleteAccount() {
    if (!m_cloud || !signedIn()) return;
    setBusy(true);
    QPointer<CloudController> self(this);
    m_cloud->deleteAccount([self](CloudError err) {
        if (!self) return;
        self->setBusy(false);
        if (err) { self->reportError(err); return; }
        self->m_app.say(tr("Account deleted."));
        emit self->accountDeleted();
    });
}

// ---- Groups & members

void CloudController::refreshGroups() {
    if (!m_cloud || !signedIn()) return;
    setBusy(true);
    QPointer<CloudController> self(this);
    m_cloud->listGroups([self](QVector<CloudGroup> groups, CloudError err) {
        if (!self) return;
        self->setBusy(false);
        if (err) { self->reportError(err); return; }
        self->m_groups.setGroups(std::move(groups));
        if (!self->m_currentGroupId.isEmpty()) {
            if (const auto g = self->m_groups.findById(self->m_currentGroupId)) {
                self->m_currentGroup = GroupsModel::toMap(*g);
                emit self->currentGroupChanged();
            } else {
                self->closeGroup();
            }
        }
    });
}

void CloudController::openGroup(const QString& gid) {
    if (gid.isEmpty()) return;
    const auto g = m_groups.findById(gid);
    if (!g) return;
    m_currentGroupId = gid;
    m_currentGroup = GroupsModel::toMap(*g);
    m_boardSearch.clear();
    m_sharedBoards.clear();
    m_members.clear();
    m_invites.clear();
    emit boardFilterChanged();
    emit currentGroupChanged();
    emit membersChanged();
    emit invitesChanged();
    refreshGroupBoards();
}

void CloudController::closeGroup() {
    if (m_currentGroupId.isEmpty()) return;
    m_currentGroupId.clear();
    m_currentGroup.clear();
    m_sharedBoards.clear();
    m_members.clear();
    m_invites.clear();
    m_likers.clear();
    emit currentGroupChanged();
    emit membersChanged();
    emit invitesChanged();
    emit likersChanged();
}

void CloudController::createGroup(const QString& name) {
    if (!m_cloud || !signedIn()) return;
    const QString clean = name.trimmed();
    if (clean.isEmpty()) return;
    setBusy(true);
    QPointer<CloudController> self(this);
    m_cloud->createGroup(clean, [self](CloudGroup group, CloudError err) {
        if (!self) return;
        self->setBusy(false);
        if (err) { self->reportError(err); return; }
        self->m_groups.upsertGroup(group);
        self->m_app.say(tr("Created group “%1”.").arg(group.name));
        emit self->groupCreated(group.id);
    });
}

void CloudController::renameGroup(const QString& gid, const QString& name) {
    if (!m_cloud || !signedIn()) return;
    const QString clean = name.trimmed();
    if (gid.isEmpty() || clean.isEmpty()) return;
    setBusy(true);
    QPointer<CloudController> self(this);
    m_cloud->renameGroup(gid, clean, [self, gid, clean](CloudError err) {
        if (!self) return;
        self->setBusy(false);
        if (err) { self->reportError(err); return; }
        if (auto g = self->m_groups.findById(gid)) {
            g->name = clean;
            self->m_groups.upsertGroup(*g);
            if (self->m_currentGroupId == gid) {
                self->m_currentGroup = GroupsModel::toMap(*g);
                emit self->currentGroupChanged();
            }
        }
        self->m_app.say(tr("Group renamed to “%1”.").arg(clean));
    });
}

void CloudController::deleteGroup(const QString& gid) {
    if (!m_cloud || !signedIn() || gid.isEmpty()) return;
    setBusy(true);
    QPointer<CloudController> self(this);
    m_cloud->deleteGroup(gid, [self, gid](CloudError err) {
        if (!self) return;
        self->setBusy(false);
        if (err) { self->reportError(err); return; }
        self->m_groups.removeGroup(gid);
        if (self->m_currentGroupId == gid) self->closeGroup();
        self->syncUser();
        emit self->authChanged();
        self->m_app.say(tr("Group deleted."));
    });
}

void CloudController::leaveGroup(const QString& gid) {
    if (!m_cloud || !signedIn() || gid.isEmpty()) return;
    setBusy(true);
    QPointer<CloudController> self(this);
    m_cloud->leaveGroup(gid, [self, gid](CloudError err) {
        if (!self) return;
        self->setBusy(false);
        if (err) { self->reportError(err); return; }
        self->m_groups.removeGroup(gid);
        if (self->m_currentGroupId == gid) self->closeGroup();
        self->m_app.say(tr("You left the group."));
    });
}

void CloudController::loadMembers(const QString& gid) {
    if (!m_cloud || !signedIn() || gid.isEmpty()) return;
    m_membersLoading = true;
    emit membersChanged();
    QPointer<CloudController> self(this);
    m_cloud->listMembers(gid, [self, gid](QVector<GroupMember> members, CloudError err) {
        if (!self) return;
        self->m_membersLoading = false;
        if (err) { emit self->membersChanged(); self->reportError(err); return; }
        QVariantList out;
        out.reserve(members.size());
        for (const GroupMember& m : members) {
            out.append(QVariantMap{
                {QStringLiteral("userId"), m.userId},
                {QStringLiteral("displayName"), m.displayName},
                {QStringLiteral("avatarUrl"), m.avatarUrl.toString()},
                {QStringLiteral("role"), GroupsModel::roleKey(m.role)},
                {QStringLiteral("roleLabel"), GroupsModel::roleLabel(m.role)},
                {QStringLiteral("roleRank"), int(m.role)},
                {QStringLiteral("joinedAt"), m.joinedAt > 0 ? BoardsModel::dateText(m.joinedAt) : QString()}
            });
        }
        self->m_members = std::move(out);
        emit self->membersChanged();
        if (auto g = self->m_groups.findById(gid)) {
            if (g->memberCount != int(members.size())) {
                g->memberCount = int(members.size());
                self->m_groups.upsertGroup(*g);
                if (self->m_currentGroupId == gid) {
                    self->m_currentGroup = GroupsModel::toMap(*g);
                    emit self->currentGroupChanged();
                }
            }
        }
    });
}

void CloudController::setMemberRole(const QString& gid, const QString& uid, const QString& role) {
    if (!m_cloud || !signedIn() || gid.isEmpty() || uid.isEmpty()) return;
    const GroupRole r = role == u"admin" ? GroupRole::Admin : GroupRole::Member;
    QPointer<CloudController> self(this);
    m_cloud->setMemberRole(gid, uid, r, [self, gid](CloudError err) {
        if (!self) return;
        if (err) { self->reportError(err); return; }
        self->loadMembers(gid);
    });
}

void CloudController::removeMember(const QString& gid, const QString& uid) {
    if (!m_cloud || !signedIn() || gid.isEmpty() || uid.isEmpty()) return;
    QPointer<CloudController> self(this);
    m_cloud->removeMember(gid, uid, [self, gid](CloudError err) {
        if (!self) return;
        if (err) { self->reportError(err); return; }
        self->m_app.say(tr("Member removed."));
        self->loadMembers(gid);
    });
}

// ---- Invites

void CloudController::loadInvites(const QString& gid) {
    if (!m_cloud || !signedIn() || gid.isEmpty()) return;
    m_invitesLoading = true;
    emit invitesChanged();
    QPointer<CloudController> self(this);
    m_cloud->listInvites(gid, [self](QVector<GroupInvite> invites, CloudError err) {
        if (!self) return;
        self->m_invitesLoading = false;
        if (err) { emit self->invitesChanged(); self->reportError(err); return; }
        QVariantList out;
        out.reserve(invites.size());
        for (const GroupInvite& inv : invites) {
            out.append(QVariantMap{
                {QStringLiteral("code"), inv.code},
                {QStringLiteral("groupId"), inv.groupId},
                {QStringLiteral("expiresAt"), inv.expiresAt},
                {QStringLiteral("expiresText"), formatDate(inv.expiresAt)},
                {QStringLiteral("maxUses"), inv.maxUses},
                {QStringLiteral("usedCount"), inv.usedCount}
            });
        }
        self->m_invites = std::move(out);
        emit self->invitesChanged();
    });
}

void CloudController::createInvite(const QString& gid, int expiresHours, int maxUses) {
    if (!m_cloud || !signedIn() || gid.isEmpty()) return;
    QPointer<CloudController> self(this);
    m_cloud->createInvite(gid, expiresHours, maxUses, [self, gid](GroupInvite inv, CloudError err) {
        if (!self) return;
        if (err) { self->reportError(err); return; }
        self->loadInvites(gid);
        emit self->inviteCreated(inv.code);
        self->m_app.say(tr("Invite created: %1").arg(inv.code));
    });
}

void CloudController::revokeInvite(const QString& gid, const QString& code) {
    if (!m_cloud || !signedIn() || gid.isEmpty() || code.isEmpty()) return;
    QPointer<CloudController> self(this);
    m_cloud->revokeInvite(gid, code, [self, gid](CloudError err) {
        if (!self) return;
        if (err) { self->reportError(err); return; }
        self->loadInvites(gid);
        self->m_app.say(tr("Invite revoked."));
    });
}

void CloudController::joinByInvite(const QString& rawCode) {
    if (!m_cloud || !signedIn()) return;
    const QString code = extractInviteCode(rawCode);
    if (code.isEmpty()) return;
    setBusy(true);
    QPointer<CloudController> self(this);
    m_cloud->joinByInvite(code, [self](CloudGroup group, CloudError err) {
        if (!self) return;
        self->setBusy(false);
        if (err) { self->reportError(err); return; }
        self->m_groups.upsertGroup(group);
        self->m_app.say(tr("Joined “%1”.").arg(group.name));
        emit self->groupJoined(group.id);
    });
}

// ---- Shared boards & likes

void CloudController::setBoardSort(const QString& sort) {
    if (sort == m_boardSort) return;
    if (sort != u"updated" && sort != u"likes" && sort != u"name") return;
    m_boardSort = sort;
    emit boardFilterChanged();
    refreshGroupBoards();
}

void CloudController::setBoardSearch(const QString& search) {
    if (search == m_boardSearch) return;
    m_boardSearch = search;
    emit boardFilterChanged();
    refreshGroupBoards();
}

void CloudController::refreshGroupBoards() {
    if (!m_cloud || !signedIn() || m_currentGroupId.isEmpty()) return;
    const QString gid = m_currentGroupId;
    const int request = ++m_boardsRequest;
    setBoardsLoading(true);
    QPointer<CloudController> self(this);
    m_cloud->listBoards(gid, sortEnum(), m_boardSearch, [self, gid, request](QVector<SharedBoard> boards, CloudError err) {
        if (!self) return;
        const bool newest = request == self->m_boardsRequest;
        if (self->m_currentGroupId == gid) {
            if (err) self->reportError(err);
            else self->m_sharedBoards.setBoards(std::move(boards));
        }
        if (newest) self->setBoardsLoading(false);   // after the boards, so that "no boards" does not flash up
    });
}

void CloudController::toggleLike(const QString& gid, const QString& bid) {
    if (!m_cloud || !signedIn() || gid.isEmpty() || bid.isEmpty()) return;
    bool wasLiked = false;
    int oldCount = 0;
    bool found = false;
    if (const auto b = m_sharedBoards.findById(bid)) {
        wasLiked = b->likedByMe;
        oldCount = b->likeCount;
        found = true;
    } else if (m_board.isCloudPreview()) {
        const QVariantMap pv = m_board.previewBoard();
        if (pv.value(QStringLiteral("id")).toString() == bid &&
            pv.value(QStringLiteral("groupId")).toString() == gid) {
            wasLiked = pv.value(QStringLiteral("likedByMe")).toBool();
            oldCount = pv.value(QStringLiteral("likeCount")).toInt();
            found = true;
        }
    }
    if (!found) return;

    const bool nextLiked = !wasLiked;
    const int nextCount = std::max(0, oldCount + (nextLiked ? 1 : -1));

    // Optimistic update on both model and open preview
    m_sharedBoards.setLikeState(bid, nextLiked, nextCount);
    m_board.updatePreviewLike(gid, bid, nextLiked, nextCount);

    QPointer<CloudController> self(this);
    m_cloud->setBoardLiked(gid, bid, nextLiked,
                           [self, gid, bid, wasLiked, oldCount](bool confirmedLiked, int confirmedCount, CloudError err) {
                               if (!self) return;
                               if (err) {
                                   // Rollback on error
                                   self->m_sharedBoards.setLikeState(bid, wasLiked, oldCount);
                                   self->m_board.updatePreviewLike(gid, bid, wasLiked, oldCount);
                                   self->reportError(err);
                                   return;
                               }
                               self->m_sharedBoards.setLikeState(bid, confirmedLiked, confirmedCount);
                               self->m_board.updatePreviewLike(gid, bid, confirmedLiked, confirmedCount);
                           });
}

void CloudController::loadLikers(const QString& gid, const QString& bid) {
    if (!m_cloud || !signedIn() || gid.isEmpty() || bid.isEmpty()) return;
    m_likers.clear();
    m_likersLoading = true;
    emit likersChanged();

    QPointer<CloudController> self(this);
    m_cloud->listLikers(gid, bid, [self](QVector<BoardLiker> likers, CloudError err) {
        if (!self) return;
        self->m_likersLoading = false;
        if (err) {
            emit self->likersChanged();
            self->reportError(err);
            return;
        }
        QVariantList out;
        out.reserve(likers.size());
        for (const BoardLiker& l : likers) {
            out.append(QVariantMap{
                {QStringLiteral("userId"), l.userId},
                {QStringLiteral("displayName"), l.displayName},
                {QStringLiteral("avatarUrl"), l.avatarUrl.toString()},
                {QStringLiteral("likedAt"), l.likedAt},
                {QStringLiteral("likedAtText"), l.likedAt > 0 ? BoardsModel::dateText(l.likedAt) : QString()}
            });
        }
        self->m_likers = std::move(out);
        emit self->likersChanged();
    });
}

void CloudController::deleteSharedBoard(const QString& gid, const QString& bid) {
    if (!m_cloud || !signedIn() || gid.isEmpty() || bid.isEmpty()) return;
    QPointer<CloudController> self(this);
    m_cloud->deleteSharedBoard(gid, bid, [self, gid, bid](CloudError err) {
        if (!self) return;
        if (err) { self->reportError(err); return; }
        self->m_sharedBoards.removeBoard(bid);
        if (auto g = self->m_groups.findById(gid)) {
            g->boardCount = std::max(0, g->boardCount - 1);
            self->m_groups.upsertGroup(*g);
            if (self->m_currentGroupId == gid) {
                self->m_currentGroup = GroupsModel::toMap(*g);
                emit self->currentGroupChanged();
            }
        }
        self->syncUser();
        emit self->authChanged();
        self->m_app.say(tr("Shared board removed."));
    });
}

void CloudController::cancelTransfer() {
    ++m_transferRun;                               // whatever still arrives for the cancelled one is ignored
    if (m_cloud) m_cloud->cancelTransfer();
    setTransfer(false, 0.0, {});
}

// ---- Multi-group sharing & updates

bool CloudController::isOpenLocally(QUuid id) const {
    return m_board.session() && !m_board.isCloudPreview() && m_board.session()->boardId() == id;
}

BoardInfo CloudController::localBoard(QUuid id) const {
    if (id.isNull()) return {};
    for (BoardInfo b : m_services.library->boards()) {
        if (b.id != id) continue;
        if (isOpenLocally(id)) {
            b.modified = m_board.session()->snapshot().modified;
            b.title = m_board.session()->title();
        }
        return b;
    }
    return {};
}

QVariantList CloudController::linksForBoard(const QString& localBoardId) const {
    if (!m_cloud) return {};
    const QUuid uid = QUuid::fromString(localBoardId);
    if (uid.isNull()) return {};
    if (isOpenLocally(uid)) return m_board.shareLinks();
    const QVector<BoardShareLink> links = m_cloud->linksForBoard(uid);
    if (links.isEmpty()) return {};
    const BoardInfo local = localBoard(uid);
    QVariantList out;
    for (const BoardShareLink& link : links) {
        const bool hasLocalChanges = link.isOutdated(local.modified, local.title);
        out.append(QVariantMap{
            {QStringLiteral("groupId"), link.groupId},
            {QStringLiteral("groupName"), link.groupName},
            {QStringLiteral("sharedBoardId"), link.sharedBoardId},
            {QStringLiteral("version"), link.version},
            {QStringLiteral("uploadedModified"), link.uploadedModified},
            {QStringLiteral("hasLocalChanges"), hasLocalChanges}
        });
    }
    return out;
}

CloudController::ExtractedBoard CloudController::extractLocalBoard(QUuid localId) {
    ExtractedBoard out;
    if (localId.isNull()) {
        out.error = tr("Board not found.");
        return out;
    }

    // Case 1: board is currently open in BoardController
    if (isOpenLocally(localId)) {
        m_board.finishAndFlush();
        IBoardSession& s = *m_board.session();
        out.snapshot = s.snapshot();
        out.assets = collectAssets(out.snapshot.objects, s.assets());
        return out;
    }

    // Case 2: open briefly via IBoardLibrary
    OpenResult r = m_services.library->open(localId);
    if (!r.session) {
        out.error = r.error.isEmpty() ? tr("Could not open board for sharing.") : r.error;
        return out;
    }
    out.snapshot = r.session->snapshot();
    out.assets = collectAssets(out.snapshot.objects, r.session->assets());
    r.session.reset();
    return out;
}

void CloudController::shareLocalBoard(const QString& localBoardId, const QStringList& groupIds) {
    if (!m_cloud || !signedIn() || groupIds.isEmpty() || m_transferActive) return;
    const QUuid localId = QUuid::fromString(localBoardId);
    ExtractedBoard ex = extractLocalBoard(localId);
    if (!ex.error.isEmpty()) {
        m_app.say(ex.error);
        emit shareFinished(false);
        return;
    }
    upload(localId, std::move(ex), groupIds, false);
}

void CloudController::updateSharedBoards(const QString& localBoardId, const QStringList& groupIds) {
    if (!m_cloud || !signedIn() || m_transferActive) return;
    const QUuid localId = QUuid::fromString(localBoardId);
    if (isOpenLocally(localId)) m_board.finishText();
    QStringList targets;                           // only where there is something new
    for (const QVariant& v : linksForBoard(localBoardId)) {
        const QVariantMap l = v.toMap();
        const QString gid = l.value(QStringLiteral("groupId")).toString();
        if (l.value(QStringLiteral("hasLocalChanges")).toBool() && (groupIds.isEmpty() || groupIds.contains(gid))) targets.append(gid);
    }
    if (targets.isEmpty()) return;

    ExtractedBoard ex = extractLocalBoard(localId);
    if (!ex.error.isEmpty()) {
        m_app.say(ex.error);
        emit shareFinished(false);
        return;
    }
    upload(localId, std::move(ex), targets, true);
}

void CloudController::upload(QUuid localId, ExtractedBoard ex, QStringList groupIds, bool updateOnly) {
    beginTransfer(updateOnly ? QStringLiteral("update") : QStringLiteral("share"), localId.toString(QUuid::WithoutBraces),
                  updateOnly ? tr("Updating shared board…") : tr("Sharing board…"));
    const auto start = [this, localId, ex = std::move(ex), groupIds = std::move(groupIds), updateOnly](QImage picture) {
        if (picture.isNull()) picture = QImage::fromData(localBoard(localId).thumbnail, "PNG");
        runUploadQueue(localId, ex.snapshot, ex.assets, std::move(picture), groupIds, updateOnly);
    };
    // The library renews its picture of a board only when the board is left, so an open one is drawn now.
    if (!isOpenLocally(localId)) { start({}); return; }
    QPointer<CloudController> self(this);
    m_board.drawThumbnail([self, start, run = m_transferRun](const QImage& picture) {
        if (self && run == self->m_transferRun) start(picture);
    });
}

void CloudController::runUploadQueue(QUuid localId, BoardSnapshot snap, AssetMap assets, QImage thumb,
                                     QStringList groupIds, bool updateOnly) {
    struct QueueState {
        QUuid localId;
        BoardSnapshot snap;
        AssetMap assets;
        QImage thumb;
        QStringList groupIds;
        bool updateOnly = false;
        int run = 0;                               // the transfer it belongs to
        bool stopped = false;
        int index = 0;
        int succeeded = 0;
        QString lastGroupName;
        QVector<BoardShareLink> existingLinks;
    };

    auto state = std::make_shared<QueueState>();
    state->localId = localId;
    state->snap = std::move(snap);
    state->assets = std::move(assets);
    state->thumb = std::move(thumb);
    state->groupIds = std::move(groupIds);
    state->updateOnly = updateOnly;
    state->run = m_transferRun;
    state->existingLinks = m_cloud->linksForBoard(localId);

    QPointer<CloudController> self(this);
    auto step = std::make_shared<std::function<void()>>();
    *step = [self, state, step]() {
        if (!self || !self->m_cloud) return;
        const int total = int(state->groupIds.size());
        const bool cancelled = state->stopped || state->run != self->m_transferRun;
        if (cancelled || state->index >= total) {
            const bool ok = !cancelled && state->succeeded > 0;
            if (state->run == self->m_transferRun) self->setTransfer(false, 0.0, {});   // not one started since
            self->syncUser();
            emit self->authChanged();
            self->m_board.refreshShareLinks();
            if (!self->m_currentGroupId.isEmpty() && state->groupIds.contains(self->m_currentGroupId)) {
                self->refreshGroupBoards();
            }
            if (self->signedIn()) self->refreshGroups();
            if (ok) {
                if (state->updateOnly) {
                    self->m_app.say(state->succeeded > 1
                                        ? tr("Updated shared board in %1 groups.").arg(state->succeeded)
                                        : tr("Updated shared board."));
                } else {
                    self->m_app.say(state->succeeded > 1
                                        ? tr("Shared to %1 groups.").arg(state->succeeded)
                                        : (state->lastGroupName.isEmpty()
                                               ? tr("Board shared.")
                                               : tr("Shared to “%1”.").arg(state->lastGroupName)));
                }
            }
            emit self->shareFinished(ok);
            return;
        }

        const QString gid = state->groupIds[state->index];
        const int idx = state->index;
        const QString groupName = self->m_groups.findById(gid) ? self->m_groups.findById(gid)->name : QString();
        const QString label = state->updateOnly
                                  ? tr("Updating (%1/%2)…").arg(idx + 1).arg(total)
                                  : tr("Sharing (%1/%2)…").arg(idx + 1).arg(total);
        self->setTransfer(true, double(idx) / double(total), label);

        const auto progressCb = [self, idx, total, label, run = state->run](double p) {
            if (!self || run != self->m_transferRun) return;
            self->setTransfer(true, (double(idx) + std::clamp(p, 0.0, 1.0)) / double(total), label);
        };

        // Check if already linked to this group
        std::optional<BoardShareLink> existing;
        for (const BoardShareLink& l : state->existingLinks) {
            if (l.groupId == gid) { existing = l; break; }
        }

        const auto doneCb = [self, state, step, groupName](SharedBoard, CloudError err) {
            if (!self) return;
            if (err) {
                self->reportError(err);
                if (err.code == CloudErrorCode::Cancelled) {
                    state->stopped = true;
                }
            } else {
                state->succeeded += 1;
                state->lastGroupName = groupName;
            }
            state->index += 1;
            (*step)();
        };

        if (existing) {
            self->m_cloud->updateSharedBoard(*existing, state->snap, state->assets, state->thumb, progressCb, doneCb);
        } else if (!state->updateOnly) {
            self->m_cloud->shareBoard(gid, state->snap, state->assets, state->thumb, progressCb, doneCb);
        } else {
            state->index += 1;
            (*step)();
        }
    };
    (*step)();
}

// ---- Preview & copy

void CloudController::openPreview(const QString& gid, const QString& bid) {
    if (!m_cloud || !signedIn() || gid.isEmpty() || bid.isEmpty() || m_transferActive) return;
    beginTransfer(QStringLiteral("preview"), bid, tr("Loading preview…"));
    const int run = m_transferRun;
    QPointer<CloudController> self(this);
    m_cloud->openPreview(
        gid, bid,
        [self, run](double p) {
            if (!self || run != self->m_transferRun) return;
            self->setTransfer(true, p, tr("Loading preview…"));
        },
        [self, run](std::shared_ptr<IBoardSession> session, SharedBoard meta, CloudError err) {
            if (!self || run != self->m_transferRun) return;
            self->setTransfer(false, 0.0, {});
            if (err || !session) {
                self->reportError(err ? err : CloudError{CloudErrorCode::ServerError, tr("Could not open preview.")});
                return;
            }
            self->m_app.openPreviewSession(std::move(session), meta);
        });
}

void CloudController::copyPreviewToLocal() {
    if (!m_board.isCloudPreview()) return;
    const QVariantMap pv = m_board.previewBoard();
    copySharedBoard(pv.value(QStringLiteral("groupId")).toString(), pv.value(QStringLiteral("id")).toString());
}

void CloudController::copySharedBoard(const QString& gid, const QString& bid) {
    if (!m_cloud || !signedIn() || gid.isEmpty() || bid.isEmpty() || m_transferActive) return;
    const QUuid existingId = m_cloud->copiedLocalBoardId(QStringLiteral("shared:%1").arg(bid));
    if (!existingId.isNull()) {
        const BoardInfo info = localBoard(existingId);
        if (!info.id.isNull()) {
            emit copyConflictDetected(gid, bid, info.id.toString(QUuid::WithoutBraces), info.title);
            return;
        }
    }
    performCopySharedBoard(gid, bid, {});
}

void CloudController::copySharedBoardResolved(const QString& gid, const QString& bid,
                                              bool replaceExisting, const QString& existingLocalId) {
    if (!m_cloud || !signedIn() || gid.isEmpty() || bid.isEmpty() || m_transferActive) return;
    performCopySharedBoard(gid, bid, replaceExisting ? QUuid::fromString(existingLocalId) : QUuid{});
}

void CloudController::performCopySharedBoard(const QString& gid, const QString& bid, QUuid replaceLocalId) {
    const bool replaced = !replaceLocalId.isNull();
    const QString label = replaced ? tr("Replacing copy in My Boards…") : tr("Copying to My Boards…");
    beginTransfer(QStringLiteral("copy"), bid, label);
    const int run = m_transferRun;
    QPointer<CloudController> self(this);
    m_cloud->copyToLocal(
        gid, bid, *m_services.library,
        [self, run, label](double p) {
            if (!self || run != self->m_transferRun) return;
            self->setTransfer(true, p, label);
        },
        [self, run, replaced](QUuid localId, CloudError err) {
            if (!self) return;
            if (run == self->m_transferRun) self->setTransfer(false, 0.0, {});
            if (err || localId.isNull()) {
                self->reportError(err ? err : CloudError{CloudErrorCode::ServerError, tr("Could not copy board.")});
                return;
            }
            const QString idStr = localId.toString(QUuid::WithoutBraces);
            self->m_app.say(replaced ? tr("Replaced copy in My Boards.") : tr("Copied to My Boards."),
                            tr("Open"), [self, idStr]() {
                if (self) self->m_app.openLocalBoard(idStr);
            });
            emit self->boardCopied(idStr);
        },
        replaceLocalId);
}

// ---- Live Collaboration Rooms

void CloudController::refreshActiveLiveRooms() {
    if (!m_cloud || !signedIn()) {
        m_activeLiveRooms.clear();
        m_activeLiveRoomsLoading = false;
        emit activeLiveRoomsChanged();
        return;
    }
    m_activeLiveRoomsLoading = true;
    emit activeLiveRoomsChanged();
    const QPointer<CloudController> self(this);
    m_cloud->listActiveLiveRooms([self](QVector<LiveActiveRoom> rooms, CloudError err) {
        if (!self) return;
        self->m_activeLiveRoomsLoading = false;
        if (err) {
            self->reportError(err);
        } else {
            QVariantList list;
            list.reserve(rooms.size());
            for (const auto& r : rooms) {
                list.append(QVariantMap{
                    {QStringLiteral("code"), r.code},
                    {QStringLiteral("title"), r.title},
                    {QStringLiteral("readOnly"), r.readOnly},
                    {QStringLiteral("createdAt"), r.createdAt},
                    {QStringLiteral("expiresAt"), r.expiresAt}
                });
            }
            self->m_activeLiveRooms = std::move(list);
        }
        emit self->activeLiveRoomsChanged();
    });
}

void CloudController::createLiveRoom(const QString& localBoardIdOrEmpty, const QString& title,
                                     bool readOnly, int backgroundPresetIndex) {
    if (!m_cloud || !signedIn() || m_liveBusy) return;
    clearError();

    BoardStyle style;
    const auto presets = m_services.settings->backgroundPresets();
    if (backgroundPresetIndex >= 0 && backgroundPresetIndex < presets.size()) {
        style = presets[backgroundPresetIndex].style;
    } else {
        const QUuid defId = m_services.settings->defaultBackgroundPreset();
        for (const auto& p : presets) {
            if (p.id == defId) { style = p.style; break; }
        }
    }

    std::optional<BoardSnapshot> seedSnap;
    AssetMap seedAssets;
    QString finalTitle = title.trimmed();
    if (!localBoardIdOrEmpty.trimmed().isEmpty()) {
        const QUuid localId = QUuid::fromString(localBoardIdOrEmpty);
        if (localId.isNull()) {
            reportError({CloudErrorCode::InvalidData, tr("Invalid local board selected.")});
            return;
        }
        ExtractedBoard ext = extractLocalBoard(localId);
        if (!ext.error.isEmpty()) {
            reportError({CloudErrorCode::ServerError, ext.error});
            return;
        }
        if (finalTitle.isEmpty()) finalTitle = ext.snapshot.title;
        style = ext.snapshot.style;
        seedSnap = std::move(ext.snapshot);
        seedAssets = std::move(ext.assets);
    }
    if (finalTitle.isEmpty()) finalTitle = tr("Live Room");

    m_liveBusy = true;
    emit liveBusyChanged();
    const QPointer<CloudController> self(this);
    m_cloud->createLiveRoom(
        finalTitle, style, readOnly, std::move(seedSnap), std::move(seedAssets),
        [self](std::shared_ptr<ILiveSession> session, CloudError err) {
            if (!self) return;
            self->m_liveBusy = false;
            emit self->liveBusyChanged();
            if (err || !session) {
                self->reportError(err ? err : CloudError{CloudErrorCode::ServerError, tr("Could not create live room.")});
                return;
            }
            const QString code = session->roomInfo().code;
            self->m_app.openLiveSession(std::move(session));
            emit self->liveRoomOpened(code);
        });
}

void CloudController::joinLiveRoom(const QString& rawCode) {
    if (!m_cloud || !signedIn() || m_liveBusy) return;
    const QString code = rawCode.trimmed().toUpper();
    if (code.isEmpty()) return;
    clearError();

    m_liveBusy = true;
    emit liveBusyChanged();
    const QPointer<CloudController> self(this);
    m_cloud->joinLiveRoom(code, [self](std::shared_ptr<ILiveSession> session, CloudError err) {
        if (!self) return;
        self->m_liveBusy = false;
        emit self->liveBusyChanged();
        if (err || !session) {
            self->reportError(err ? err : CloudError{CloudErrorCode::ServerError, tr("Could not join live room.")});
            return;
        }
        const QString joinedCode = session->roomInfo().code;
        self->m_app.openLiveSession(std::move(session));
        emit self->liveRoomOpened(joinedCode);
    });
}

void CloudController::endActiveLiveRoom(const QString& code) {
    if (!m_cloud || !signedIn() || code.trimmed().isEmpty()) return;
    clearError();
    const QPointer<CloudController> self(this);
    m_cloud->endLiveRoom(code, [self](CloudError err) {
        if (!self) return;
        if (err) {
            self->reportError(err);
            return;
        }
        self->m_app.say(tr("Live room ended."));
        self->refreshActiveLiveRooms();
    });
}

// ---- Helpers

void CloudController::copyToClipboard(const QString& text) const {
    if (QClipboard* cb = QGuiApplication::clipboard()) {
        cb->setText(text);
    }
    m_app.say(tr("Copied to clipboard."));
}

QString CloudController::formatBytes(qint64 bytes) {
    const qint64 safe = std::max<qint64>(0, bytes);
    if (safe < 1024) return tr("%1 B").arg(safe);
    if (safe < 1024 * 1024) return tr("%1 KB").arg(QString::number(double(safe) / 1024.0, 'f', 1));
    if (safe < 1024LL * 1024 * 1024) return tr("%1 MB").arg(QString::number(double(safe) / (1024.0 * 1024.0), 'f', 1));
    return tr("%1 GB").arg(QString::number(double(safe) / (1024.0 * 1024.0 * 1024.0), 'f', 2));
}

QString CloudController::formatDate(qint64 ms) {
    if (ms <= 0) return {};
    return QLocale::system().toString(QDateTime::fromMSecsSinceEpoch(ms), QLocale::ShortFormat);
}

QString CloudController::initials(const QString& name) {
    const QStringList parts = name.trimmed().split(u' ', Qt::SkipEmptyParts);
    if (parts.isEmpty()) return QStringLiteral("?");
    if (parts.size() == 1) return parts[0].left(2).toUpper();
    return (parts.first().left(1) + parts.last().left(1)).toUpper();
}

}  // namespace wb
