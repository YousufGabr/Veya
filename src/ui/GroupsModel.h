// List model of private groups the signed-in user belongs to.
#pragma once
#include "Cloud.h"
#include <QAbstractListModel>
#include <QVariantMap>
#include <optional>

namespace wb {

class GroupsModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Role {
        IdRole = Qt::UserRole + 1,
        NameRole,
        OwnerIdRole,
        MyRoleRole,
        MyRoleRankRole,
        MemberCountRole,
        BoardCountRole,
        UpdatedAtRole
    };

    explicit GroupsModel(QObject* parent = nullptr);

    int count() const { return int(m_items.size()); }
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setGroups(QVector<CloudGroup> groups);
    void upsertGroup(const CloudGroup& group);
    void removeGroup(const QString& gid);
    void clear();

    std::optional<CloudGroup> findById(const QString& gid) const;
    const QVector<CloudGroup>& items() const { return m_items; }

    Q_INVOKABLE QVariantMap get(int index) const;
    Q_INVOKABLE int indexOf(const QString& gid) const;

    static QString roleKey(GroupRole role);
    static QString roleLabel(GroupRole role);
    static QVariantMap toMap(const CloudGroup& group);

signals:
    void countChanged();

private:
    QVector<CloudGroup> m_items;
};

}  // namespace wb
