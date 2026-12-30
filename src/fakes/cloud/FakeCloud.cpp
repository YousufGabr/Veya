#include "FakeCloud.h"
#include "CollabCodec.h"
#include "LiveSession.h"
#include "PreviewSession.h"
#include "Services.h"
#include "ShareCodec.h"
#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QRandomGenerator>
#include <algorithm>
#include <utility>

namespace wb {
namespace {

CloudError makeErr(CloudErrorCode code, const QString& msg) { return {code, msg}; }

QByteArray toPng(const QImage& img) {
    if (img.isNull()) return {};
    QByteArray data;
    QBuffer buf(&data);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    return data;
}

QString normalizeCode(const QString& raw) {
    return raw.trimmed().toUpper();
}

int roleRank(GroupRole r) {
    switch (r) {
    case GroupRole::Owner: return 2;
    case GroupRole::Admin: return 1;
    case GroupRole::Member: return 0;
    }
    return 0;
}

}  // namespace

FakeCloudService::FakeCloudService(QObject* parent) : ICloudService(parent) {}

qint64 FakeCloudService::nextTimestamp() { return ++m_clock; }

void FakeCloudService::setConfigured(bool configured) { m_configured = configured; }
void FakeCloudService::setOffline(bool offline) { m_offline = offline; }

void FakeCloudService::simulateTokenFailure(bool fail, const QString& message) {
    m_tokenFailure = fail;
    m_tokenFailureMessage = message.isEmpty() ? QStringLiteral("Session expired. Please sign in again.") : message;
}

CloudUser FakeCloudService::seedUser(const QString& id, const QString& displayName, const QString& email,
                                     const QUrl& avatarUrl) {
    CloudUser u;
    u.id = id;
    u.displayName = displayName;
    u.email = email.isEmpty() ? QStringLiteral("%1@example.com").arg(id) : email;
    u.avatarUrl = avatarUrl;
    u.storageUsedBytes = 0;
    u.storageLimitBytes = m_defaultStorageLimitBytes;
    u.maxBoardBytes = m_maxBoardBytes;
    m_users.insert(id, u);
    return u;
}

void FakeCloudService::signInAs(const QString& userId) {
    if (!m_users.contains(userId)) {
        seedUser(userId, userId);
    }
    m_tokenFailure = false;
    m_currentUserId = userId;
    emit authChanged();
}

CloudGroup FakeCloudService::seedGroup(const QString& name, const QString& ownerId) {
    if (!m_users.contains(ownerId)) seedUser(ownerId, ownerId);
    const qint64 now = nextTimestamp();
    GroupEntry g;
    g.info.id = QStringLiteral("grp_%1").arg(m_nextGroupSeq++);
    g.info.name = name.trimmed();
    g.info.ownerId = ownerId;
    g.info.createdAt = now;
    g.info.updatedAt = now;
    g.members.insert(ownerId, {GroupRole::Owner, now});
    m_groups.insert(g.info.id, g);
    return buildGroupView(g, ownerId);
}

void FakeCloudService::expireInvite(const QString& code) {
    const QString norm = normalizeCode(code);
    if (auto it = m_invites.find(norm); it != m_invites.end()) {
        it->info.expiresAt = m_clock - 1;
    }
}

void FakeCloudService::corruptStoredBoardBundle(const QString& gid, const QString& bid, const QByteArray& bytes) {
    if (auto it = m_boards.find(bid); it != m_boards.end() && it->meta.groupId == gid) {
        it->bundleBytes = bytes;
    }
}

void FakeCloudService::corruptStoredBoardAsset(const QString& gid, const QString& bid, const AssetHash& hash,
                                               const QByteArray& bytes) {
    if (auto it = m_boards.find(bid); it != m_boards.end() && it->meta.groupId == gid) {
        if (auto aIt = it->assets.find(hash); aIt != it->assets.end()) {
            aIt->first = bytes;
        }
    }
}

bool FakeCloudService::configured() const { return m_configured; }

bool FakeCloudService::signedIn() const {
    return !m_currentUserId.isEmpty() && m_users.contains(m_currentUserId);
}

std::optional<CloudUser> FakeCloudService::currentUser() const {
    if (!signedIn()) return std::nullopt;
    return m_users.value(m_currentUserId);
}

void FakeCloudService::signIn() {
    if (!m_configured || m_offline) return;
    if (!m_users.contains(QStringLiteral("usr_demo"))) {
        seedUser(QStringLiteral("usr_demo"), QStringLiteral("Demo User"), QStringLiteral("demo@example.com"));
    }
    m_tokenFailure = false;
    m_currentUserId = QStringLiteral("usr_demo");
    emit authChanged();
}

void FakeCloudService::cancelSignIn() {}

void FakeCloudService::signOut() {
    if (m_currentUserId.isEmpty()) return;
    m_currentUserId.clear();
    emit authChanged();
}

CloudError FakeCloudService::checkReady() const {
    if (!m_configured) {
        return makeErr(CloudErrorCode::Offline, QStringLiteral("Online features are not configured."));
    }
    if (m_offline) {
        return makeErr(CloudErrorCode::Offline, QStringLiteral("You are offline."));
    }
    if (m_tokenFailure) {
        return makeErr(CloudErrorCode::Unauthorized, m_tokenFailureMessage);
    }
    if (!signedIn()) {
        return makeErr(CloudErrorCode::Unauthorized, QStringLiteral("Sign in required."));
    }
    return {};
}

CloudError FakeCloudService::checkMembership(const QString& gid, GroupRole minRole, GroupEntry** outGroup) {
    if (const auto err = checkReady()) return err;
    const auto gIt = m_groups.find(gid);
    if (gIt == m_groups.end()) {
        return makeErr(CloudErrorCode::NotFound, QStringLiteral("Group not found."));
    }
    const auto mIt = gIt->members.find(m_currentUserId);
    if (mIt == gIt->members.end()) {
        return makeErr(CloudErrorCode::Forbidden, QStringLiteral("You are not a member of this group."));
    }
    if (roleRank(mIt->role) < roleRank(minRole)) {
        return makeErr(CloudErrorCode::Forbidden, QStringLiteral("You do not have permission for this action."));
    }
    if (outGroup) *outGroup = &(*gIt);
    return {};
}

QString FakeCloudService::generateInviteCode() const {
    static constexpr char Alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    constexpr int AlphaLen = 32;
    for (;;) {
        QString code;
        code.reserve(9);
        for (int i = 0; i < 8; ++i) {
            if (i == 4) code.append(u'-');
            code.append(QLatin1Char(Alphabet[QRandomGenerator::system()->bounded(AlphaLen)]));
        }
        if (!m_invites.contains(code)) return code;
    }
}

CloudGroup FakeCloudService::buildGroupView(const GroupEntry& g, const QString& uid) const {
    CloudGroup out = g.info;
    out.myRole = g.members.value(uid).role;
    out.memberCount = int(g.members.size());
    out.boardCount = int(g.boardIds.size());
    return out;
}

SharedBoard FakeCloudService::buildBoardView(const StoredBoard& b, const QString& uid) const {
    SharedBoard out = b.meta;
    if (const auto uIt = m_users.find(b.meta.ownerId); uIt != m_users.end()) {
        out.ownerName = uIt->displayName;
        out.ownerAvatarUrl = uIt->avatarUrl;
    }
    out.likeCount = int(b.likers.size());
    out.likedByMe = b.likers.contains(uid);
    return out;
}

void FakeCloudService::recalcUserStorage(const QString& uid) {
    auto uIt = m_users.find(uid);
    if (uIt == m_users.end()) return;
    qint64 total = 0;
    for (const auto& b : m_boards) {
        if (b.meta.ownerId == uid) total += b.meta.sizeBytes;
    }
    uIt->storageUsedBytes = total;
}

void FakeCloudService::upsertLink(const BoardShareLink& link) {
    auto& list = m_links[link.localBoardId];
    for (auto& existing : list) {
        if (existing.groupId == link.groupId && existing.sharedBoardId == link.sharedBoardId) {
            existing = link;
            emit linksChanged(link.localBoardId);
            return;
        }
    }
    list.append(link);
    emit linksChanged(link.localBoardId);
}

void FakeCloudService::removeLinksForSharedBoard(const QString& sharedBoardId) {
    QVector<QUuid> changed;
    for (auto it = m_links.begin(); it != m_links.end();) {
        auto& list = it.value();
        const auto oldSize = list.size();
        list.erase(std::remove_if(list.begin(), list.end(),
                                  [&](const BoardShareLink& l) { return l.sharedBoardId == sharedBoardId; }),
                   list.end());
        if (list.size() != oldSize) changed.append(it.key());
        if (list.isEmpty()) it = m_links.erase(it);
        else ++it;
    }
    for (const auto& id : changed) emit linksChanged(id);
}

Result<std::pair<BoardSnapshot, AssetMap>> FakeCloudService::decodeAndVerify(const StoredBoard& b) const {
    const auto decoded = decodeShareBundle(b.bundleBytes);
    if (!decoded) return {std::nullopt, decoded.error};
    AssetMap verified;
    for (const auto& meta : decoded.value->assets) {
        const auto aIt = b.assets.constFind(meta.hash);
        if (aIt == b.assets.constEnd()) {
            return {std::nullopt, QStringLiteral("Missing referenced asset in shared board.")};
        }
        if (aIt->first.size() != meta.size || aIt->second != meta.mime
            || !verifyAssetBytes(aIt->first, meta.hash, meta.mime, m_maxAssetBytes)) {
            return {std::nullopt, QStringLiteral("Shared board asset failed integrity check.")};
        }
        verified.insert(meta.hash, *aIt);
    }
    return {std::make_pair(decoded.value->snapshot, std::move(verified)), {}};
}

CloudError FakeCloudService::encodeAndCheckQuota(const BoardSnapshot& snap, const AssetMap& assets,
                                                 qint64 previousBoardBytes, QByteArray& outBundle,
                                                 qint64& outTotalBytes) const {
    qint64 assetsBytes = 0;
    for (auto it = assets.constBegin(); it != assets.constEnd(); ++it) {
        if (it->first.size() > m_maxAssetBytes) {
            return makeErr(CloudErrorCode::TooLarge, QStringLiteral("An asset exceeds the 15 MB limit."));
        }
        assetsBytes += it->first.size();
    }
    const auto encoded = encodeShareBundle(snap, assets);
    if (!encoded) {
        return makeErr(CloudErrorCode::InvalidData, encoded.error);
    }
    outBundle = *encoded.value;
    outTotalBytes = outBundle.size() + assetsBytes;
    if (outTotalBytes > m_maxBoardBytes) {
        return makeErr(CloudErrorCode::TooLarge, QStringLiteral("Board exceeds the maximum share size."));
    }
    const CloudUser u = m_users.value(m_currentUserId);
    if (u.storageUsedBytes - previousBoardBytes + outTotalBytes > u.storageLimitBytes) {
        return makeErr(CloudErrorCode::QuotaExceeded, QStringLiteral("Storage quota exceeded."));
    }
    return {};
}

void FakeCloudService::refreshProfile(std::function<void(CloudError)> cb) {
    if (cb) cb(checkReady());
}

void FakeCloudService::updateDisplayName(const QString& name, std::function<void(CloudError)> cb) {
    if (const auto err = checkReady()) { if (cb) cb(err); return; }
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 80) {
        if (cb) cb(makeErr(CloudErrorCode::InvalidData, QStringLiteral("Display name must be 1 to 80 characters.")));
        return;
    }
    m_users[m_currentUserId].displayName = trimmed;
    emit authChanged();
    if (cb) cb({});
}

void FakeCloudService::deleteAccount(std::function<void(CloudError)> cb) {
    if (const auto err = checkReady()) { if (cb) cb(err); return; }
    const QString uid = m_currentUserId;

    // 1. Delete owned groups and everything in them.
    QVector<QString> ownedGroups;
    for (auto it = m_groups.constBegin(); it != m_groups.constEnd(); ++it) {
        if (it->info.ownerId == uid) ownedGroups.append(it.key());
    }
    for (const auto& gid : ownedGroups) {
        const auto g = m_groups.take(gid);
        for (const auto& bid : g.boardIds) {
            m_boards.remove(bid);
            removeLinksForSharedBoard(bid);
        }
        for (auto it = m_invites.begin(); it != m_invites.end();) {
            if (it->info.groupId == gid) it = m_invites.erase(it);
            else ++it;
        }
    }

    // 2. Remove user's boards from other groups.
    QVector<QString> userBoards;
    for (auto it = m_boards.constBegin(); it != m_boards.constEnd(); ++it) {
        if (it->meta.ownerId == uid) userBoards.append(it.key());
    }
    for (const auto& bid : userBoards) {
        const auto b = m_boards.take(bid);
        if (auto gIt = m_groups.find(b.meta.groupId); gIt != m_groups.end()) {
            gIt->boardIds.removeAll(bid);
        }
        removeLinksForSharedBoard(bid);
    }

    // 3. Remove user's memberships and likes.
    for (auto gIt = m_groups.begin(); gIt != m_groups.end(); ++gIt) {
        gIt->members.remove(uid);
    }
    for (auto bIt = m_boards.begin(); bIt != m_boards.end(); ++bIt) {
        bIt->likers.remove(uid);
    }

    m_users.remove(uid);
    m_currentUserId.clear();
    emit authChanged();
    if (cb) cb({});
}

void FakeCloudService::listGroups(std::function<void(QVector<CloudGroup>, CloudError)> cb) {
    if (const auto err = checkReady()) { if (cb) cb({}, err); return; }
    QVector<CloudGroup> out;
    for (const auto& g : m_groups) {
        if (g.members.contains(m_currentUserId)) {
            out.append(buildGroupView(g, m_currentUserId));
        }
    }
    std::sort(out.begin(), out.end(), [](const CloudGroup& a, const CloudGroup& b) {
        return a.updatedAt > b.updatedAt;
    });
    if (cb) cb(std::move(out), {});
}

void FakeCloudService::createGroup(const QString& name, std::function<void(CloudGroup, CloudError)> cb) {
    if (const auto err = checkReady()) { if (cb) cb({}, err); return; }
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 80) {
        if (cb) cb({}, makeErr(CloudErrorCode::InvalidData, QStringLiteral("Group name must be 1 to 80 characters.")));
        return;
    }
    int count = 0;
    for (const auto& g : m_groups) {
        if (g.members.contains(m_currentUserId)) ++count;
    }
    if (count >= m_maxGroupsPerUser) {
        if (cb) cb({}, makeErr(CloudErrorCode::QuotaExceeded, QStringLiteral("Group limit reached.")));
        return;
    }
    const auto view = seedGroup(trimmed, m_currentUserId);
    if (cb) cb(view, {});
}

void FakeCloudService::renameGroup(const QString& gid, const QString& name, std::function<void(CloudError)> cb) {
    GroupEntry* g = nullptr;
    if (const auto err = checkMembership(gid, GroupRole::Admin, &g)) { if (cb) cb(err); return; }
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 80) {
        if (cb) cb(makeErr(CloudErrorCode::InvalidData, QStringLiteral("Group name must be 1 to 80 characters.")));
        return;
    }
    g->info.name = trimmed;
    g->info.updatedAt = nextTimestamp();
    if (cb) cb({});
}

void FakeCloudService::deleteGroup(const QString& gid, std::function<void(CloudError)> cb) {
    GroupEntry* g = nullptr;
    if (const auto err = checkMembership(gid, GroupRole::Owner, &g)) { if (cb) cb(err); return; }
    QSet<QString> affectedOwners;
    for (const auto& bid : g->boardIds) {
        if (const auto bIt = m_boards.find(bid); bIt != m_boards.end()) {
            affectedOwners.insert(bIt->meta.ownerId);
            m_boards.erase(bIt);
        }
        removeLinksForSharedBoard(bid);
    }
    for (auto it = m_invites.begin(); it != m_invites.end();) {
        if (it->info.groupId == gid) it = m_invites.erase(it);
        else ++it;
    }
    m_groups.remove(gid);
    for (const auto& ownerId : affectedOwners) recalcUserStorage(ownerId);
    if (cb) cb({});
}

void FakeCloudService::listMembers(const QString& gid, std::function<void(QVector<GroupMember>, CloudError)> cb) {
    GroupEntry* g = nullptr;
    if (const auto err = checkMembership(gid, GroupRole::Member, &g)) { if (cb) cb({}, err); return; }
    QVector<GroupMember> out;
    out.reserve(g->members.size());
    for (auto it = g->members.constBegin(); it != g->members.constEnd(); ++it) {
        const auto u = m_users.value(it.key());
        out.append(GroupMember{it.key(), u.displayName, u.avatarUrl, it->role, it->joinedAt});
    }
    std::sort(out.begin(), out.end(), [](const GroupMember& a, const GroupMember& b) {
        if (roleRank(a.role) != roleRank(b.role)) return roleRank(a.role) > roleRank(b.role);
        return a.joinedAt < b.joinedAt;
    });
    if (cb) cb(std::move(out), {});
}

void FakeCloudService::setMemberRole(const QString& gid, const QString& uid, GroupRole role,
                                     std::function<void(CloudError)> cb) {
    GroupEntry* g = nullptr;
    if (const auto err = checkMembership(gid, GroupRole::Owner, &g)) { if (cb) cb(err); return; }
    if (role == GroupRole::Owner) {
        if (cb) cb(makeErr(CloudErrorCode::InvalidData, QStringLiteral("Cannot assign owner role directly.")));
        return;
    }
    auto mIt = g->members.find(uid);
    if (mIt == g->members.end()) {
        if (cb) cb(makeErr(CloudErrorCode::NotFound, QStringLiteral("Member not found.")));
        return;
    }
    if (mIt->role == GroupRole::Owner) {
        if (cb) cb(makeErr(CloudErrorCode::Forbidden, QStringLiteral("Cannot change the owner's role.")));
        return;
    }
    mIt->role = role;
    if (cb) cb({});
}

void FakeCloudService::removeMember(const QString& gid, const QString& uid, std::function<void(CloudError)> cb) {
    GroupEntry* g = nullptr;
    if (const auto err = checkMembership(gid, GroupRole::Admin, &g)) { if (cb) cb(err); return; }
    const GroupRole actorRole = g->members.value(m_currentUserId).role;
    const auto targetIt = g->members.find(uid);
    if (targetIt == g->members.end()) {
        if (cb) cb(makeErr(CloudErrorCode::NotFound, QStringLiteral("Member not found.")));
        return;
    }
    if (targetIt->role == GroupRole::Owner) {
        if (cb) cb(makeErr(CloudErrorCode::Forbidden, QStringLiteral("Cannot remove the group owner.")));
        return;
    }
    if (actorRole == GroupRole::Admin && targetIt->role == GroupRole::Admin) {
        if (cb) cb(makeErr(CloudErrorCode::Forbidden, QStringLiteral("Admins cannot remove other admins.")));
        return;
    }
    g->members.erase(targetIt);
    if (cb) cb({});
}

void FakeCloudService::leaveGroup(const QString& gid, std::function<void(CloudError)> cb) {
    GroupEntry* g = nullptr;
    if (const auto err = checkMembership(gid, GroupRole::Member, &g)) { if (cb) cb(err); return; }
    if (g->members.value(m_currentUserId).role == GroupRole::Owner) {
        if (cb) cb(makeErr(CloudErrorCode::Forbidden, QStringLiteral("Owners must delete the group before leaving.")));
        return;
    }
    g->members.remove(m_currentUserId);
    if (cb) cb({});
}

void FakeCloudService::listInvites(const QString& gid, std::function<void(QVector<GroupInvite>, CloudError)> cb) {
    if (const auto err = checkMembership(gid, GroupRole::Admin)) { if (cb) cb({}, err); return; }
    QVector<GroupInvite> out;
    for (const auto& inv : m_invites) {
        if (inv.info.groupId == gid && !inv.revoked) {
            out.append(inv.info);
        }
    }
    if (cb) cb(std::move(out), {});
}

void FakeCloudService::createInvite(const QString& gid, int expiresInHours, int maxUses,
                                    std::function<void(GroupInvite, CloudError)> cb) {
    if (const auto err = checkMembership(gid, GroupRole::Admin)) { if (cb) cb({}, err); return; }
    if (expiresInHours <= 0 || maxUses < 0) {
        if (cb) cb({}, makeErr(CloudErrorCode::InvalidData, QStringLiteral("Invalid invite parameters.")));
        return;
    }
    const QString code = generateInviteCode();
    GroupInvite inv;
    inv.code = code;
    inv.groupId = gid;
    inv.joinUrl = QStringLiteral("whiteboard://join/%1").arg(code);
    inv.expiresAt = nextTimestamp() + qint64(expiresInHours) * 3600LL * 1000LL;
    inv.maxUses = maxUses;
    inv.usedCount = 0;
    m_invites.insert(code, InviteEntry{inv, false});
    if (cb) cb(inv, {});
}

void FakeCloudService::revokeInvite(const QString& gid, const QString& code, std::function<void(CloudError)> cb) {
    if (const auto err = checkMembership(gid, GroupRole::Admin)) { if (cb) cb(err); return; }
    const QString norm = normalizeCode(code);
    auto it = m_invites.find(norm);
    if (it == m_invites.end() || it->info.groupId != gid) {
        if (cb) cb(makeErr(CloudErrorCode::NotFound, QStringLiteral("Invite not found.")));
        return;
    }
    it->revoked = true;
    if (cb) cb({});
}

void FakeCloudService::joinByInvite(const QString& code, std::function<void(CloudGroup, CloudError)> cb) {
    if (const auto err = checkReady()) { if (cb) cb({}, err); return; }
    const QString norm = normalizeCode(code);
    auto invIt = m_invites.find(norm);
    if (invIt == m_invites.end() || invIt->revoked) {
        if (cb) cb({}, makeErr(CloudErrorCode::NotFound, QStringLiteral("Invite code is invalid or revoked.")));
        return;
    }
    if (invIt->info.expiresAt <= m_clock) {
        if (cb) cb({}, makeErr(CloudErrorCode::Forbidden, QStringLiteral("Invite code has expired.")));
        return;
    }
    if (invIt->info.maxUses > 0 && invIt->info.usedCount >= invIt->info.maxUses) {
        if (cb) cb({}, makeErr(CloudErrorCode::Forbidden, QStringLiteral("Invite code has reached its usage limit.")));
        return;
    }
    auto gIt = m_groups.find(invIt->info.groupId);
    if (gIt == m_groups.end()) {
        if (cb) cb({}, makeErr(CloudErrorCode::NotFound, QStringLiteral("Group no longer exists.")));
        return;
    }
    if (gIt->members.contains(m_currentUserId)) {
        if (cb) cb({}, makeErr(CloudErrorCode::Conflict, QStringLiteral("You are already a member of this group.")));
        return;
    }
    if (int(gIt->members.size()) >= m_maxMembersPerGroup) {
        if (cb) cb({}, makeErr(CloudErrorCode::QuotaExceeded, QStringLiteral("This group has reached the 100-member limit.")));
        return;
    }
    invIt->info.usedCount += 1;
    gIt->members.insert(m_currentUserId, {GroupRole::Member, nextTimestamp()});
    if (cb) cb(buildGroupView(*gIt, m_currentUserId), {});
}

void FakeCloudService::listBoards(const QString& gid, BoardSort sort, const QString& search,
                                  std::function<void(QVector<SharedBoard>, CloudError)> cb) {
    GroupEntry* g = nullptr;
    if (const auto err = checkMembership(gid, GroupRole::Member, &g)) { if (cb) cb({}, err); return; }
    const QString query = search.trimmed();
    QVector<SharedBoard> out;
    for (const auto& bid : g->boardIds) {
        const auto bIt = m_boards.constFind(bid);
        if (bIt == m_boards.constEnd()) continue;
        if (!query.isEmpty() && !bIt->meta.title.contains(query, Qt::CaseInsensitive)) continue;
        out.append(buildBoardView(*bIt, m_currentUserId));
    }
    std::sort(out.begin(), out.end(), [sort](const SharedBoard& a, const SharedBoard& b) {
        switch (sort) {
        case BoardSort::Likes:
            if (a.likeCount != b.likeCount) return a.likeCount > b.likeCount;
            if (a.updatedAt != b.updatedAt) return a.updatedAt > b.updatedAt;
            return a.id < b.id;
        case BoardSort::Name: {
            const int cmp = QString::compare(a.title, b.title, Qt::CaseInsensitive);
            if (cmp != 0) return cmp < 0;
            return a.updatedAt > b.updatedAt;
        }
        case BoardSort::Updated:
            if (a.updatedAt != b.updatedAt) return a.updatedAt > b.updatedAt;
            return a.id < b.id;
        }
        return false;
    });
    if (cb) cb(std::move(out), {});
}

void FakeCloudService::shareBoard(const QString& gid, const BoardSnapshot& snap, const AssetMap& assets,
                                  const QImage& thumb, std::function<void(double)> progress,
                                  std::function<void(SharedBoard, CloudError)> cb) {
    if (m_holdTransfers) {
        m_heldTransfers.append({[=, this] { shareBoard(gid, snap, assets, thumb, progress, cb); }, [cb](CloudError e) { if (cb) cb({}, e); }});
        return;
    }
    GroupEntry* g = nullptr;
    if (const auto err = checkMembership(gid, GroupRole::Member, &g)) { if (cb) cb({}, err); return; }
    if (int(g->boardIds.size()) >= m_maxBoardsPerGroup) {
        if (cb) cb({}, makeErr(CloudErrorCode::QuotaExceeded, QStringLiteral("Group board limit reached.")));
        return;
    }
    QByteArray bundle;
    qint64 totalBytes = 0;
    if (const auto err = encodeAndCheckQuota(snap, assets, 0, bundle, totalBytes)) {
        if (cb) cb({}, err);
        return;
    }
    if (progress) progress(0.5);

    const qint64 now = nextTimestamp();
    StoredBoard sb;
    sb.localBoardId = snap.boardId;
    sb.meta.id = QStringLiteral("sbd_%1").arg(m_nextBoardSeq++);
    sb.meta.groupId = gid;
    sb.meta.ownerId = m_currentUserId;
    sb.meta.sourceBoardId = snap.boardId.toString(QUuid::WithoutBraces);
    sb.meta.title = snap.title;
    sb.meta.version = 1;
    sb.meta.sizeBytes = totalBytes;
    sb.meta.createdAt = now;
    sb.meta.updatedAt = now;
    sb.bundleBytes = std::move(bundle);
    sb.assets = assets;
    sb.thumbnailPng = toPng(thumb);

    const QString bid = sb.meta.id;
    m_boards.insert(bid, std::move(sb));
    g->boardIds.append(bid);
    g->info.updatedAt = now;
    recalcUserStorage(m_currentUserId);

    if (!snap.boardId.isNull()) {
        upsertLink(BoardShareLink{snap.boardId, gid, g->info.name, bid, 1, snap.modified, snap.title, shareContentHash(snap)});
    }
    if (progress) progress(1.0);
    if (cb) cb(buildBoardView(m_boards.value(bid), m_currentUserId), {});
}

void FakeCloudService::updateSharedBoard(const BoardShareLink& link, const BoardSnapshot& snap,
                                         const AssetMap& assets, const QImage& thumb,
                                         std::function<void(double)> progress,
                                         std::function<void(SharedBoard, CloudError)> cb) {
    if (m_holdTransfers) {
        m_heldTransfers.append({[=, this] { updateSharedBoard(link, snap, assets, thumb, progress, cb); }, [cb](CloudError e) { if (cb) cb({}, e); }});
        return;
    }
    GroupEntry* g = nullptr;
    if (const auto err = checkMembership(link.groupId, GroupRole::Member, &g)) { if (cb) cb({}, err); return; }
    auto bIt = m_boards.find(link.sharedBoardId);
    if (bIt == m_boards.end() || bIt->meta.groupId != link.groupId) {
        if (cb) cb({}, makeErr(CloudErrorCode::NotFound, QStringLiteral("Shared board not found.")));
        return;
    }
    const GroupRole actorRole = g->members.value(m_currentUserId).role;
    if (bIt->meta.ownerId != m_currentUserId && roleRank(actorRole) < roleRank(GroupRole::Admin)) {
        if (cb) cb({}, makeErr(CloudErrorCode::Forbidden, QStringLiteral("You cannot update this shared board.")));
        return;
    }

    QByteArray bundle;
    qint64 totalBytes = 0;
    if (const auto err = encodeAndCheckQuota(snap, assets, bIt->meta.sizeBytes, bundle, totalBytes)) {
        if (cb) cb({}, err);
        return;
    }
    if (progress) progress(0.5);

    const qint64 now = nextTimestamp();
    bIt->meta.title = snap.title;
    bIt->meta.version += 1;
    bIt->meta.sizeBytes = totalBytes;
    bIt->meta.updatedAt = now;
    bIt->bundleBytes = std::move(bundle);
    bIt->assets = assets;
    bIt->thumbnailPng = toPng(thumb);
    g->info.updatedAt = now;
    recalcUserStorage(bIt->meta.ownerId);

    const QUuid localId = link.localBoardId.isNull() ? snap.boardId : link.localBoardId;
    if (!localId.isNull()) {
        upsertLink(BoardShareLink{localId, link.groupId, g->info.name, link.sharedBoardId,
                                  bIt->meta.version, snap.modified, snap.title, shareContentHash(snap)});
    }
    if (progress) progress(1.0);
    if (cb) cb(buildBoardView(*bIt, m_currentUserId), {});
}

void FakeCloudService::releaseTransfers() {
    m_holdTransfers = false;
    for (const auto& t : std::exchange(m_heldTransfers, {})) t.run();
}

void FakeCloudService::cancelTransfer() {
    for (const auto& t : std::exchange(m_heldTransfers, {})) t.cancel(makeErr(CloudErrorCode::Cancelled, QStringLiteral("Transfer cancelled.")));
}

void FakeCloudService::openPreview(const QString& gid, const QString& bid,
                                   std::function<void(double)> progress,
                                   std::function<void(std::shared_ptr<IBoardSession>, SharedBoard, CloudError)> cb) {
    if (m_holdTransfers) {
        m_heldTransfers.append({[=, this] { openPreview(gid, bid, progress, cb); }, [cb](CloudError e) { if (cb) cb(nullptr, {}, e); }});
        return;
    }
    if (const auto err = checkMembership(gid, GroupRole::Member)) { if (cb) cb(nullptr, {}, err); return; }
    const auto bIt = m_boards.constFind(bid);
    if (bIt == m_boards.constEnd() || bIt->meta.groupId != gid) {
        if (cb) cb(nullptr, {}, makeErr(CloudErrorCode::NotFound, QStringLiteral("Shared board not found.")));
        return;
    }
    if (progress) progress(0.5);
    const auto decoded = decodeAndVerify(*bIt);
    if (!decoded) {
        if (cb) cb(nullptr, {}, makeErr(CloudErrorCode::InvalidData, decoded.error));
        return;
    }
    BoardSnapshot snap = decoded.value->first;
    snap.boardId = newId();
    auto session = std::make_shared<PreviewSession>(snap, decoded.value->second);
    if (progress) progress(1.0);
    if (cb) cb(std::move(session), buildBoardView(*bIt, m_currentUserId), {});
}

void FakeCloudService::copyToLocal(const QString& gid, const QString& bid, IBoardLibrary& library,
                                   std::function<void(double)> progress,
                                   std::function<void(QUuid, CloudError)> cb,
                                   QUuid replaceLocalId) {
    if (m_holdTransfers) {
        m_heldTransfers.append({[=, this, &library] { copyToLocal(gid, bid, library, progress, cb, replaceLocalId); }, [cb](CloudError e) { if (cb) cb({}, e); }});
        return;
    }
    if (const auto err = checkMembership(gid, GroupRole::Member)) { if (cb) cb({}, err); return; }
    const auto bIt = m_boards.constFind(bid);
    if (bIt == m_boards.constEnd() || bIt->meta.groupId != gid) {
        if (cb) cb({}, makeErr(CloudErrorCode::NotFound, QStringLiteral("Shared board not found.")));
        return;
    }
    if (progress) progress(0.5);
    const auto decoded = decodeAndVerify(*bIt);
    if (!decoded) {
        if (cb) cb({}, makeErr(CloudErrorCode::InvalidData, decoded.error));
        return;
    }
    BoardSnapshot snap = decoded.value->first;
    snap.boardId = replaceLocalId.isNull() ? newId() : replaceLocalId;
    snap.pens.clear();                                           // the library then takes the default pens of this user
    snap.created = snap.modified = nextTimestamp();
    const auto saved = replaceLocalId.isNull()
        ? library.add(snap, decoded.value->second, bIt->thumbnailPng)
        : library.replace(replaceLocalId, snap, decoded.value->second, bIt->thumbnailPng);
    if (!saved) {
        if (cb) cb({}, makeErr(CloudErrorCode::ServerError, saved.error));
        return;
    }
    recordCopiedLocalBoard(QStringLiteral("shared:%1").arg(bid), *saved.value);
    if (progress) progress(1.0);
    if (cb) cb(*saved.value, {});
}

QUuid FakeCloudService::copiedLocalBoardId(const QString& sourceKey) const {
    if (m_currentUserId.isEmpty()) return {};
    return m_copies.value(m_currentUserId).value(sourceKey);
}

void FakeCloudService::recordCopiedLocalBoard(const QString& sourceKey, QUuid localBoardId) {
    if (m_currentUserId.isEmpty() || sourceKey.isEmpty()) return;
    if (localBoardId.isNull()) {
        m_copies[m_currentUserId].remove(sourceKey);
        return;
    }
    m_copies[m_currentUserId].insert(sourceKey, localBoardId);
}

void FakeCloudService::deleteSharedBoard(const QString& gid, const QString& bid, std::function<void(CloudError)> cb) {
    GroupEntry* g = nullptr;
    if (const auto err = checkMembership(gid, GroupRole::Member, &g)) { if (cb) cb(err); return; }
    const auto bIt = m_boards.find(bid);
    if (bIt == m_boards.end() || bIt->meta.groupId != gid) {
        if (cb) cb(makeErr(CloudErrorCode::NotFound, QStringLiteral("Shared board not found.")));
        return;
    }
    const GroupRole actorRole = g->members.value(m_currentUserId).role;
    if (bIt->meta.ownerId != m_currentUserId && roleRank(actorRole) < roleRank(GroupRole::Admin)) {
        if (cb) cb(makeErr(CloudErrorCode::Forbidden, QStringLiteral("You cannot delete this shared board.")));
        return;
    }
    const QString ownerId = bIt->meta.ownerId;
    m_boards.erase(bIt);
    g->boardIds.removeAll(bid);
    recalcUserStorage(ownerId);
    removeLinksForSharedBoard(bid);
    if (cb) cb({});
}

QVector<BoardShareLink> FakeCloudService::linksForBoard(QUuid localBoardId) const {
    return m_links.value(localBoardId);
}

void FakeCloudService::setBoardLiked(const QString& gid, const QString& bid, bool liked,
                                     std::function<void(bool, int, CloudError)> cb) {
    if (const auto err = checkMembership(gid, GroupRole::Member)) { if (cb) cb(false, 0, err); return; }
    auto bIt = m_boards.find(bid);
    if (bIt == m_boards.end() || bIt->meta.groupId != gid) {
        if (cb) cb(false, 0, makeErr(CloudErrorCode::NotFound, QStringLiteral("Shared board not found.")));
        return;
    }
    if (liked) {
        if (!bIt->likers.contains(m_currentUserId)) {
            bIt->likers.insert(m_currentUserId, nextTimestamp());
        }
    } else {
        bIt->likers.remove(m_currentUserId);
    }
    if (cb) cb(liked, int(bIt->likers.size()), {});
}

void FakeCloudService::listLikers(const QString& gid, const QString& bid,
                                  std::function<void(QVector<BoardLiker>, CloudError)> cb) {
    if (const auto err = checkMembership(gid, GroupRole::Member)) { if (cb) cb({}, err); return; }
    const auto bIt = m_boards.constFind(bid);
    if (bIt == m_boards.constEnd() || bIt->meta.groupId != gid) {
        if (cb) cb({}, makeErr(CloudErrorCode::NotFound, QStringLiteral("Shared board not found.")));
        return;
    }
    QVector<BoardLiker> out;
    out.reserve(bIt->likers.size());
    for (auto it = bIt->likers.constBegin(); it != bIt->likers.constEnd(); ++it) {
        const auto u = m_users.value(it.key());
        out.append(BoardLiker{it.key(), u.displayName, u.avatarUrl, it.value()});
    }
    std::sort(out.begin(), out.end(), [](const BoardLiker& a, const BoardLiker& b) {
        return a.likedAt > b.likedAt;
    });
    if (cb) cb(std::move(out), {});
}

// ---- In-memory Fake Live Rooms (for offline UI & integration tests) ----

struct FakeCloudService::FakeLiveRoom {
    LiveRoomInfo info;
    BoardStyle style;
    qint64 seq = 0;
    QHash<ObjectId, ObjectPtr> objects;
    AssetMap assets;
    QHash<ObjectId, LiveLockState> locks;
    QVector<LiveBannedUser> bannedUsers;
    bool isBanned(const QString& userId) const {
        return std::any_of(bannedUsers.begin(), bannedUsers.end(), [&](const auto& b) { return b.userId == userId; });
    }

    struct PeerConn {
        LivePeer peer;
        QPointer<ILiveTransport> transport;
    };
    QVector<PeerConn> conns;
    QHash<QString, LiveAccess> access;      // of people who differ from the room; stays when they leave

    bool canEdit(const LivePeer& p) const {
        const LiveAccess a = access.value(p.userId, LiveAccess::Room);
        return p.isHost || (a == LiveAccess::Room ? !info.readOnly : a == LiveAccess::Edit);
    }

    void broadcast(const LiveServerMsg& msg, const ILiveTransport* exclude = nullptr) {
        for (const auto& c : conns) {
            if (c.transport && c.transport.data() != exclude) {
                emit c.transport->serverMessageReceived(msg);
            }
        }
    }

    QVector<LivePeer> peerList() const {
        QVector<LivePeer> out;
        for (const auto& c : conns) {
            if (c.transport) out.append(c.peer);
        }
        return out;
    }

    QVector<ShareAssetMeta> assetMetas() const {
        QVector<ShareAssetMeta> out;
        for (auto it = assets.constBegin(); it != assets.constEnd(); ++it) {
            out.append({it.key(), it->second, qint64(it->first.size())});
        }
        return out;
    }

    void end(const QString& reason, qint64 graceUntil) {
        if (info.ended) return;
        info.ended = true;
        info.readOnly = true;
        info.assetGraceUntil = graceUntil;
        locks.clear();
        broadcast(LiveRoomEndedMsg{reason, graceUntil});
        conns.clear();
    }
};

namespace {

class FakeLiveAssetStore final : public ILiveAssetStore {
public:
    explicit FakeLiveAssetStore(std::shared_ptr<FakeCloudService::FakeLiveRoom> room)
        : m_room(std::move(room)) {}

    AssetHash put(const QByteArray& data, const QString& mime) override {
        const AssetHash hash = QCryptographicHash::hash(data, QCryptographicHash::Sha256);
        if (m_room && !m_room->assets.contains(hash)) {
            m_room->assets.insert(hash, {data, mime});
            m_newlyAdded.append({hash, mime, qint64(data.size())});
        }
        return hash;
    }

    QByteArray get(const AssetHash& hash) const override {
        return m_room ? m_room->assets.value(hash).first : QByteArray();
    }

    QString mime(const AssetHash& hash) const override {
        return m_room ? m_room->assets.value(hash).second : QString();
    }

    void registerRemoteAssets(const QVector<ShareAssetMeta>&) override {}
    void fetchAllMissing(std::function<void(CloudError)> cb) override {
        if (cb) cb({});
    }
    AssetMap allLoadedAssets() const override {
        return m_room ? m_room->assets : AssetMap{};
    }
    QVector<ShareAssetMeta> takeNewlyAddedMetas() override {
        return std::exchange(m_newlyAdded, {});
    }

private:
    std::shared_ptr<FakeCloudService::FakeLiveRoom> m_room;
    QVector<ShareAssetMeta> m_newlyAdded;
};

class FakeLiveTransport final : public ILiveTransport {
public:
    FakeLiveTransport(std::shared_ptr<FakeCloudService::FakeLiveRoom> room, LivePeer peer)
        : m_room(std::move(room)), m_peer(std::move(peer)) {}

    void sendOp(const LiveOp& op) override {
        if (!m_room || m_room->info.ended) return;
        if (!m_room->canEdit(m_peer)) {
            emit serverMessageReceived(LiveErrorMsg{QStringLiteral("forbidden"),
                                                    QStringLiteral("You can only view this room"), op.clientOpId});
            return;
        }
        for (const auto& ch : op.changes) {
            const auto it = m_room->locks.constFind(ch.id);
            if (it != m_room->locks.constEnd() && it->ownerUserId != m_peer.userId) {
                emit serverMessageReceived(LiveErrorMsg{QStringLiteral("conflict"),
                                                        QStringLiteral("%1 is editing this item").arg(it->ownerName),
                                                        op.clientOpId});
                return;
            }
        }
        for (const auto& ch : op.changes) {
            if (!ch.cbor.has_value()) {
                m_room->objects.remove(ch.id);
            } else if (const auto dec = decodeObject(*ch.cbor)) {
                m_room->objects.insert(ch.id, *dec.value);
            }
        }
        if (op.styleCbor.has_value()) {
            if (const auto st = decodeStyle(*op.styleCbor)) m_room->style = *st.value;
        }
        if (op.title.has_value()) {
            m_room->info.title = *op.title;
        }
        ++m_room->seq;
        emit serverMessageReceived(LiveAckMsg{op.clientOpId, m_room->seq});

        LiveOp out = op;
        out.seq = m_room->seq;
        out.userId = m_peer.userId;
        m_room->broadcast(LiveOpMsg{out}, this);
    }

    void sendCursor(QPointF boardPos, ToolId tool) override {
        if (!m_room || m_room->info.ended) return;
        m_room->broadcast(LiveCursorMsg{LiveCursor{m_peer.userId, boardPos, tool}}, this);
    }

    void sendLiveInk(const LiveInkChunk& chunk) override {
        if (!m_room || m_room->info.ended) return;
        if (!m_room->canEdit(m_peer)) return;
        LiveInkChunk out = chunk;
        out.userId = m_peer.userId;
        m_room->broadcast(LiveInkMsg{std::move(out)}, this);
    }

    void sendLivePreview(const LivePreviewUpdate& preview) override {
        if (!m_room || m_room->info.ended) return;
        if (!m_room->canEdit(m_peer)) return;
        LivePreviewUpdate out = preview;
        out.userId = m_peer.userId;
        m_room->broadcast(LivePreviewMsg{std::move(out)}, this);
    }

    void sendLockAcquire(ObjectId id) override {
        if (!m_room || m_room->info.ended) return;
        if (!m_room->canEdit(m_peer)) {
            emit serverMessageReceived(LiveLockStateMsg{LiveLockState{id, {}, {}, false, 0}});
            return;
        }
        const auto it = m_room->locks.constFind(id);
        if (it != m_room->locks.constEnd() && it->ownerUserId != m_peer.userId) {
            LiveLockState denied = *it;
            denied.granted = false;
            emit serverMessageReceived(LiveLockStateMsg{denied});
            return;
        }
        LiveLockState ls{id, m_peer.userId, m_peer.displayName, true,
                         QDateTime::currentMSecsSinceEpoch() + 15'000};
        m_room->locks.insert(id, ls);
        m_room->broadcast(LiveLockStateMsg{ls});
    }

    void sendLockRelease(ObjectId id) override {
        if (!m_room || m_room->info.ended) return;
        const auto it = m_room->locks.constFind(id);
        if (it != m_room->locks.constEnd() && it->ownerUserId == m_peer.userId) {
            m_room->locks.erase(it);
            m_room->broadcast(LiveLockStateMsg{LiveLockState{id, {}, {}, false, 0}});
        }
    }

    void sendHostControl(LiveHostAction action, std::optional<bool> value, const QString& userId) override {
        if (!m_room || m_room->info.ended || !m_peer.isHost) return;
        if (action == LiveHostAction::SetReadOnly) {
            m_room->info.readOnly = value.value_or(true);
            m_room->broadcast(LiveRoomSettingsMsg{m_room->info.readOnly, m_room->info.locked, m_room->info.title});
        } else if (action == LiveHostAction::SetLocked) {
            m_room->info.locked = value.value_or(false);
            m_room->broadcast(LiveRoomSettingsMsg{m_room->info.readOnly, m_room->info.locked, m_room->info.title});
        } else if (action == LiveHostAction::SetUserReadOnly) {
            if (userId.isEmpty() || userId == m_peer.userId) return;
            const bool ro = value.value_or(true);
            const LiveAccess a = ro == m_room->info.readOnly ? LiveAccess::Room : ro ? LiveAccess::View : LiveAccess::Edit;
            if (a == LiveAccess::Room) m_room->access.remove(userId); else m_room->access.insert(userId, a);
            for (auto& c : m_room->conns) if (c.peer.userId == userId) c.peer.access = a;
            m_room->broadcast(LiveUserAccessMsg{userId, a});
        } else if (action == LiveHostAction::UnbanUser) {
            m_room->bannedUsers.removeIf([&](const auto& b) { return b.userId == userId; });
            emit serverMessageReceived(LiveBanListMsg{m_room->bannedUsers});
        } else if (action == LiveHostAction::KickUser || action == LiveHostAction::BanUser) {
            if (userId.isEmpty() || userId == m_peer.userId) return;
            const bool ban = action == LiveHostAction::BanUser;
            if (ban && !m_room->isBanned(userId)) {
                QString name;
                for (const auto& c : m_room->conns) if (c.peer.userId == userId) name = c.peer.displayName;
                m_room->bannedUsers.prepend({userId, name});
            }
            for (qsizetype i = m_room->conns.size() - 1; i >= 0; --i) {
                if (m_room->conns[i].peer.userId == userId) {
                    const auto kickedPeer = m_room->conns[i].peer;
                    const auto t = m_room->conns[i].transport;
                    m_room->conns.removeAt(i);
                    if (t) emit t->closedWithError(LiveCloseForbidden, ban
                        ? QStringLiteral("The host banned you from this room.")
                        : QStringLiteral("The host removed you from this room. You can join again with the code."));
                    m_room->broadcast(LivePresenceMsg{false, kickedPeer});
                }
            }
            if (ban) emit serverMessageReceived(LiveBanListMsg{m_room->bannedUsers});
        } else if (action == LiveHostAction::EndRoom) {
            m_room->end(QStringLiteral("host_ended"), QDateTime::currentMSecsSinceEpoch() + 600'000);
        }
    }

    void disconnectTransport() override {
        if (!m_room) return;
        for (qsizetype i = m_room->conns.size() - 1; i >= 0; --i) {
            if (m_room->conns[i].transport.data() == this) {
                m_room->conns.removeAt(i);
                m_room->broadcast(LivePresenceMsg{false, m_peer}, this);
            }
        }
    }

private:
    std::shared_ptr<FakeCloudService::FakeLiveRoom> m_room;
    LivePeer m_peer;
};

}  // namespace

void FakeCloudService::listActiveLiveRooms(std::function<void(QVector<LiveActiveRoom>, CloudError)> cb) {
    if (const auto err = checkReady()) { if (cb) cb({}, err); return; }
    QVector<LiveActiveRoom> out;
    for (const auto& r : m_liveRooms) {
        if (r && !r->info.ended && r->info.hostUserId == m_currentUserId) {
            out.append({r->info.code, r->info.title, r->info.readOnly, r->info.createdAt, r->info.expiresAt});
        }
    }
    std::sort(out.begin(), out.end(), [](const LiveActiveRoom& a, const LiveActiveRoom& b) {
        return a.createdAt > b.createdAt;
    });
    if (cb) cb(std::move(out), {});
}

void FakeCloudService::createLiveRoom(const QString& title, const BoardStyle& style, bool readOnly,
                                      std::optional<BoardSnapshot> seedBoard, AssetMap seedAssets,
                                      std::function<void(std::shared_ptr<ILiveSession>, CloudError)> cb) {
    if (const auto err = checkReady()) { if (cb) cb(nullptr, err); return; }
    int activeOwned = 0;
    for (const auto& r : m_liveRooms) {
        if (r && !r->info.ended && r->info.hostUserId == m_currentUserId) ++activeOwned;
    }
    if (activeOwned >= m_maxActiveLiveRoomsPerUser) {
        if (cb) cb(nullptr, makeErr(CloudErrorCode::QuotaExceeded, QStringLiteral("Maximum active live rooms reached.")));
        return;
    }

    auto room = std::make_shared<FakeLiveRoom>();
    const qint64 now = nextTimestamp();
    room->info.code = generateInviteCode();
    room->info.hostUserId = m_currentUserId;
    room->info.title = title.trimmed().isEmpty() ? QStringLiteral("Live Room") : title.trimmed().left(MaxLiveTitleChars);
    room->info.readOnly = readOnly;
    room->info.createdAt = now;
    room->info.expiresAt = now + 24LL * 60 * 60 * 1000;
    room->style = seedBoard ? seedBoard->style : style;
    if (seedBoard) {
        for (const auto& o : seedBoard->objects) {
            if (o) room->objects.insert(o->id, o);
        }
        room->assets = std::move(seedAssets);
    }
    m_liveRooms.insert(room->info.code, room);
    joinLiveRoom(room->info.code, std::move(cb));
}

void FakeCloudService::joinLiveRoom(const QString& rawCode,
                                    std::function<void(std::shared_ptr<ILiveSession>, CloudError)> cb) {
    if (const auto err = checkReady()) { if (cb) cb(nullptr, err); return; }
    QString code = rawCode.trimmed().toUpper();
    QString compact = code;
    compact.remove(u'-');
    if (compact.size() == 8) code = compact.left(4) + u'-' + compact.mid(4, 4);

    const auto room = m_liveRooms.value(code);
    if (!room || room->info.ended) {
        if (cb) cb(nullptr, makeErr(CloudErrorCode::NotFound, QStringLiteral("Live room not found or has ended.")));
        return;
    }
    const bool isHost = (m_currentUserId == room->info.hostUserId);
    if (room->isBanned(m_currentUserId)) {
        if (cb) cb(nullptr, makeErr(CloudErrorCode::Forbidden, QStringLiteral("The host banned you from this room.")));
        return;
    }
    if (room->info.locked && !isHost) {
        if (cb) cb(nullptr, makeErr(CloudErrorCode::Forbidden, QStringLiteral("This room is locked.")));
        return;
    }

    const CloudUser user = m_users.value(m_currentUserId);
    LivePeer peer;
    peer.userId = m_currentUserId;
    peer.displayName = user.displayName.isEmpty() ? QStringLiteral("Whiteboard User") : user.displayName;
    peer.avatarUrl = user.avatarUrl;
    peer.color = isHost ? 0xff2563eb : 0xff16a34a;
    peer.isHost = isHost;
    peer.access = room->access.value(peer.userId, LiveAccess::Room);

    // Single-device replacement
    for (qsizetype i = room->conns.size() - 1; i >= 0; --i) {
        if (room->conns[i].peer.userId == m_currentUserId) {
            const auto oldT = room->conns[i].transport;
            room->conns.removeAt(i);
            if (oldT) emit oldT->closedWithError(LiveCloseReplaced, QStringLiteral("Opened on another device"));
        }
    }

    auto assetStore = std::make_shared<FakeLiveAssetStore>(room);
    auto transport = std::make_shared<FakeLiveTransport>(room, peer);
    room->conns.append({peer, transport.get()});

    LiveWelcomeMsg welcome;
    welcome.code = room->info.code;
    welcome.sessionId = QStringLiteral("fake_") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    welcome.userId = peer.userId;
    welcome.hostUserId = room->info.hostUserId;
    welcome.color = peer.color;
    welcome.seq = room->seq;
    welcome.title = room->info.title;
    welcome.styleCbor = encodeStyle(room->style);
    welcome.readOnly = room->info.readOnly;
    welcome.locked = room->info.locked;
    welcome.peers = room->peerList();
    for (const auto& l : room->locks) welcome.locks.append(l);
    welcome.assets = room->assetMetas();
    welcome.catchUp = false;
    for (const auto& o : room->objects) {
        welcome.objects.append({o->id, encodeObject(*o)});
    }

    auto session = std::make_shared<LiveSession>(std::move(assetStore), std::move(transport));
    session->applyServerMessage(welcome);
    if (isHost && !room->bannedUsers.isEmpty()) session->applyServerMessage(LiveBanListMsg{room->bannedUsers});
    room->broadcast(LivePresenceMsg{true, peer}, room->conns.last().transport.data());
    if (cb) cb(std::move(session), {});
}

void FakeCloudService::endLiveRoom(const QString& rawCode, std::function<void(CloudError)> cb) {
    if (const auto err = checkReady()) { if (cb) cb(err); return; }
    QString code = rawCode.trimmed().toUpper();
    QString compact = code;
    compact.remove(u'-');
    if (compact.size() == 8) code = compact.left(4) + u'-' + compact.mid(4, 4);

    const auto room = m_liveRooms.value(code);
    if (!room) {
        if (cb) cb(makeErr(CloudErrorCode::NotFound, QStringLiteral("Live room not found.")));
        return;
    }
    if (room->info.hostUserId != m_currentUserId) {
        if (cb) cb(makeErr(CloudErrorCode::Forbidden, QStringLiteral("Only the host can end this room.")));
        return;
    }
    room->end(QStringLiteral("host_ended"), nextTimestamp() + 600'000);
    if (cb) cb({});
}

void installCloud(Services& s) {
    s.cloud = s.make<FakeCloudService>();
}

}  // namespace wb
