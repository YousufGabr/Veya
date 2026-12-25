// The boards on the home screen: filtered, sorted, with thumbnails for the image provider.
#pragma once
#include "Storage.h"
#include <QAbstractListModel>
#include <QMutex>
#include <QQuickImageProvider>

namespace wb {
// "image://wbthumb/<board id>/<version>"
class Thumbnails {
public:
    static Thumbnails& instance();
    void set(const QHash<QString, QByteArray>&);
    QImage get(const QString& id) const;
private:
    mutable QMutex m_mutex;
    QHash<QString, QByteArray> m_images;
};

class BoardsModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY viewChanged)
    Q_PROPERTY(bool byName READ byName WRITE setByName NOTIFY viewChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int total READ total NOTIFY countChanged)   // without the search
public:
    enum Role { IdRole = Qt::UserRole + 1, Title, Modified, Thumbnail, ReadOnly };
    explicit BoardsModel(IBoardLibrary&, QObject* parent = nullptr);
    void setActive(bool);                 // reads the library only while the home screen shows
    QString search() const { return m_search; }
    void setSearch(const QString&);
    bool byName() const { return m_byName; }
    void setByName(bool);
    int count() const { return int(m_shown.size()); }
    int total() const { return int(m_all.size()); }
    int rowCount(const QModelIndex& = {}) const override { return count(); }
    QVariant data(const QModelIndex&, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    Q_INVOKABLE int indexOf(const QString& id) const;
    static QString dateText(qint64 ms);
signals:
    void viewChanged();
    void countChanged();
private:
    struct Row {
        QString id, title;
        qint64 modified = 0;
        QString thumb;
        bool readOnly = false;
        bool operator==(const Row&) const = default;
    };
    void reload();
    void arrange();
    IBoardLibrary& m_library;
    QVector<Row> m_all, m_shown;
    QString m_search;
    bool m_byName = false, m_active = true, m_waiting = false;
};
}  // namespace wb
