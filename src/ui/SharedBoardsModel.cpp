#include "SharedBoardsModel.h"
#include "BoardsModel.h"

namespace wb {

SharedBoardsModel::SharedBoardsModel(QObject* parent) : QAbstractListModel(parent) {}

int SharedBoardsModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : count();
}

QVariantMap SharedBoardsModel::toMap(const SharedBoard& b) {
    return {
        {QStringLiteral("id"), b.id},
        {QStringLiteral("groupId"), b.groupId},
        {QStringLiteral("ownerId"), b.ownerId},
        {QStringLiteral("ownerName"), b.ownerName},
        {QStringLiteral("ownerAvatarUrl"), b.ownerAvatarUrl.toString()},
        {QStringLiteral("sourceBoardId"), b.sourceBoardId},
        {QStringLiteral("title"), b.title},
        {QStringLiteral("thumbnailUrl"), b.thumbnailUrl.toString()},
        {QStringLiteral("version"), b.version},
        {QStringLiteral("likeCount"), b.likeCount},
        {QStringLiteral("likedByMe"), b.likedByMe},
        {QStringLiteral("sizeBytes"), b.sizeBytes},
        {QStringLiteral("updatedAt"), b.updatedAt > 0 ? BoardsModel::dateText(b.updatedAt) : QString()}
    };
}

QVariant SharedBoardsModel::data(const QModelIndex& index, int role) const {
    if (index.row() < 0 || index.row() >= count()) return {};
    const SharedBoard& b = m_items[index.row()];
    switch (role) {
    case IdRole: return b.id;
    case GroupIdRole: return b.groupId;
    case OwnerIdRole: return b.ownerId;
    case OwnerNameRole: return b.ownerName;
    case OwnerAvatarUrlRole: return b.ownerAvatarUrl.toString();
    case SourceBoardIdRole: return b.sourceBoardId;
    case Qt::DisplayRole:
    case TitleRole: return b.title;
    case ThumbnailUrlRole: return b.thumbnailUrl.toString();
    case VersionRole: return b.version;
    case LikeCountRole: return b.likeCount;
    case LikedByMeRole: return b.likedByMe;
    case SizeBytesRole: return b.sizeBytes;
    case UpdatedAtRole: return b.updatedAt > 0 ? BoardsModel::dateText(b.updatedAt) : QString();
    default: return {};
    }
}

QHash<int, QByteArray> SharedBoardsModel::roleNames() const {
    return {
        {IdRole, QByteArrayLiteral("boardId")},
        {GroupIdRole, QByteArrayLiteral("groupId")},
        {OwnerIdRole, QByteArrayLiteral("ownerId")},
        {OwnerNameRole, QByteArrayLiteral("ownerName")},
        {OwnerAvatarUrlRole, QByteArrayLiteral("ownerAvatarUrl")},
        {SourceBoardIdRole, QByteArrayLiteral("sourceBoardId")},
        {TitleRole, QByteArrayLiteral("title")},
        {ThumbnailUrlRole, QByteArrayLiteral("thumbnailUrl")},
        {VersionRole, QByteArrayLiteral("version")},
        {LikeCountRole, QByteArrayLiteral("likeCount")},
        {LikedByMeRole, QByteArrayLiteral("likedByMe")},
        {SizeBytesRole, QByteArrayLiteral("sizeBytes")},
        {UpdatedAtRole, QByteArrayLiteral("updatedAt")}
    };
}

void SharedBoardsModel::setBoards(QVector<SharedBoard> boards) {
    beginResetModel();
    m_items = std::move(boards);
    endResetModel();
    emit countChanged();
}

void SharedBoardsModel::upsertBoard(const SharedBoard& board) {
    const int idx = indexOf(board.id);
    if (idx >= 0) {
        m_items[idx] = board;
        emit dataChanged(index(idx), index(idx));
        return;
    }
    beginInsertRows({}, 0, 0);
    m_items.prepend(board);
    endInsertRows();
    emit countChanged();
}

void SharedBoardsModel::removeBoard(const QString& bid) {
    const int idx = indexOf(bid);
    if (idx < 0) return;
    beginRemoveRows({}, idx, idx);
    m_items.removeAt(idx);
    endRemoveRows();
    emit countChanged();
}

bool SharedBoardsModel::setLikeState(const QString& bid, bool liked, int likeCount) {
    const int idx = indexOf(bid);
    if (idx < 0) return false;
    SharedBoard& b = m_items[idx];
    if (b.likedByMe == liked && b.likeCount == likeCount) return true;
    b.likedByMe = liked;
    b.likeCount = likeCount;
    emit dataChanged(index(idx), index(idx), {LikedByMeRole, LikeCountRole});
    return true;
}

void SharedBoardsModel::clear() {
    if (m_items.isEmpty()) return;
    beginResetModel();
    m_items.clear();
    endResetModel();
    emit countChanged();
}

std::optional<SharedBoard> SharedBoardsModel::findById(const QString& bid) const {
    const int idx = indexOf(bid);
    if (idx < 0) return std::nullopt;
    return m_items[idx];
}

int SharedBoardsModel::indexOf(const QString& bid) const {
    for (int i = 0; i < count(); ++i) {
        if (m_items[i].id == bid) return i;
    }
    return -1;
}

QVariantMap SharedBoardsModel::get(int index) const {
    if (index < 0 || index >= count()) return {};
    return toMap(m_items[index]);
}

}  // namespace wb
