#include "GroupsModel.h"
#include "BoardsModel.h"

namespace wb {

GroupsModel::GroupsModel(QObject* parent) : QAbstractListModel(parent) {}

int GroupsModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : count();
}

QString GroupsModel::roleKey(GroupRole role) {
    switch (role) {
    case GroupRole::Owner: return QStringLiteral("owner");
    case GroupRole::Admin: return QStringLiteral("admin");
    case GroupRole::Member: return QStringLiteral("member");
    }
    return QStringLiteral("member");
}

QString GroupsModel::roleLabel(GroupRole role) {
    switch (role) {
    case GroupRole::Owner: return tr("Owner");
    case GroupRole::Admin: return tr("Admin");
    case GroupRole::Member: return tr("Member");
    }
    return tr("Member");
}

QVariantMap GroupsModel::toMap(const CloudGroup& g) {
    return {
        {QStringLiteral("id"), g.id},
        {QStringLiteral("name"), g.name},
        {QStringLiteral("ownerId"), g.ownerId},
        {QStringLiteral("myRole"), roleKey(g.myRole)},
        {QStringLiteral("myRoleLabel"), roleLabel(g.myRole)},
        {QStringLiteral("myRoleRank"), int(g.myRole)},
        {QStringLiteral("memberCount"), g.memberCount},
        {QStringLiteral("boardCount"), g.boardCount},
        {QStringLiteral("updatedAt"), g.updatedAt > 0 ? BoardsModel::dateText(g.updatedAt) : QString()}
    };
}

QVariant GroupsModel::data(const QModelIndex& index, int role) const {
    if (index.row() < 0 || index.row() >= count()) return {};
    const CloudGroup& g = m_items[index.row()];
    switch (role) {
    case IdRole: return g.id;
    case Qt::DisplayRole:
    case NameRole: return g.name;
    case OwnerIdRole: return g.ownerId;
    case MyRoleRole: return roleKey(g.myRole);
    case MyRoleRankRole: return int(g.myRole);
    case MemberCountRole: return g.memberCount;
    case BoardCountRole: return g.boardCount;
    case UpdatedAtRole: return g.updatedAt > 0 ? BoardsModel::dateText(g.updatedAt) : QString();
    default: return {};
    }
}

QHash<int, QByteArray> GroupsModel::roleNames() const {
    return {
        {IdRole, QByteArrayLiteral("groupId")},
        {NameRole, QByteArrayLiteral("name")},
        {OwnerIdRole, QByteArrayLiteral("ownerId")},
        {MyRoleRole, QByteArrayLiteral("myRole")},
        {MyRoleRankRole, QByteArrayLiteral("myRoleRank")},
        {MemberCountRole, QByteArrayLiteral("memberCount")},
        {BoardCountRole, QByteArrayLiteral("boardCount")},
        {UpdatedAtRole, QByteArrayLiteral("updatedAt")}
    };
}

void GroupsModel::setGroups(QVector<CloudGroup> groups) {
    beginResetModel();
    m_items = std::move(groups);
    endResetModel();
    emit countChanged();
}

void GroupsModel::upsertGroup(const CloudGroup& group) {
    const int idx = indexOf(group.id);
    if (idx >= 0) {
        m_items[idx] = group;
        emit dataChanged(index(idx), index(idx));
        return;
    }
    beginInsertRows({}, 0, 0);
    m_items.prepend(group);
    endInsertRows();
    emit countChanged();
}

void GroupsModel::removeGroup(const QString& gid) {
    const int idx = indexOf(gid);
    if (idx < 0) return;
    beginRemoveRows({}, idx, idx);
    m_items.removeAt(idx);
    endRemoveRows();
    emit countChanged();
}

void GroupsModel::clear() {
    if (m_items.isEmpty()) return;
    beginResetModel();
    m_items.clear();
    endResetModel();
    emit countChanged();
}

std::optional<CloudGroup> GroupsModel::findById(const QString& gid) const {
    const int idx = indexOf(gid);
    if (idx < 0) return std::nullopt;
    return m_items[idx];
}

QVariantMap GroupsModel::get(int index) const {
    if (index < 0 || index >= count()) return {};
    return toMap(m_items[index]);
}

int GroupsModel::indexOf(const QString& gid) const {
    for (int i = 0; i < count(); ++i) {
        if (m_items[i].id == gid) return i;
    }
    return -1;
}

}  // namespace wb
