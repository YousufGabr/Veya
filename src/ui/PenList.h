// The pens of a board or a pen preset, as a list for QML. Keeps the count between 1 and MaxPens.
#pragma once
#include "Model.h"
#include <QAbstractListModel>
#include <QColor>
#include <functional>

namespace wb {
class PenList final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY edited)
    Q_PROPERTY(bool canAdd READ canAdd NOTIFY edited)
    Q_PROPERTY(bool canRemove READ canRemove NOTIFY edited)
public:
    enum Role { Name = Qt::UserRole + 1, TextureRole, Thickness, Color };
    explicit PenList(QObject* parent = nullptr) : QAbstractListModel(parent) {}
    std::function<void(const QVector<PenProfile>&)> save;   // called after each change made here

    void load(const QVector<PenProfile>&);                  // does not call save
    const QVector<PenProfile>& pens() const { return m_pens; }
    int count() const { return int(m_pens.size()); }
    bool canAdd() const { return !m_pens.isEmpty() && count() < MaxPens; }
    bool canRemove() const { return count() > 1; }
    int rowCount(const QModelIndex& = {}) const override { return count(); }
    QVariant data(const QModelIndex&, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE QVariantMap get(int index) const;           // name, texture, thickness, color
    Q_INVOKABLE void set(int index, const QVariantMap&);    // any of the same keys
    Q_INVOKABLE int add();                                  // index of the new pen, or -1
    Q_INVOKABLE int duplicate(int index);
    Q_INVOKABLE bool remove(int index);
    Q_INVOKABLE static QVariantMap thicknessRange(int texture);
signals:
    void edited();
private:
    int insert(int at, PenProfile);
    QVector<PenProfile> m_pens;
};
}  // namespace wb
