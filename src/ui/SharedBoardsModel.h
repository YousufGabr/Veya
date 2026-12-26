// List model of shared boards inside the currently open group, with optimistic like updates.
#pragma once
#include "Cloud.h"
#include <QAbstractListModel>
#include <QVariantMap>
#include <optional>

namespace wb {

class SharedBoardsModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Role {
        IdRole = Qt::UserRole + 1,
        GroupIdRole,
        OwnerIdRole,
        OwnerNameRole,
        OwnerAvatarUrlRole,
        SourceBoardIdRole,
        TitleRole,
        ThumbnailUrlRole,
        VersionRole,
        LikeCountRole,
        LikedByMeRole,
        SizeBytesRole,
        UpdatedAtRole
    };

    explicit SharedBoardsModel(QObject* parent = nullptr);

    int count() const { return int(m_items.size()); }
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setBoards(QVector<SharedBoard> boards);
    void upsertBoard(const SharedBoard& board);
    void removeBoard(const QString& bid);
    bool setLikeState(const QString& bid, bool liked, int likeCount);
    void clear();

    std::optional<SharedBoard> findById(const QString& bid) const;
    Q_INVOKABLE int indexOf(const QString& bid) const;
    Q_INVOKABLE QVariantMap get(int index) const;

    static QVariantMap toMap(const SharedBoard& board);

signals:
    void countChanged();

private:
    QVector<SharedBoard> m_items;
};

}  // namespace wb
