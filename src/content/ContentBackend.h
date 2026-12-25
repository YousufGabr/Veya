// What the QML files of this module use: the singleton Content in Whiteboard.Content.
#pragma once
#include "ContentImport.h"
#include "EmojiSet.h"
#include <QAbstractListModel>
#include <QVariantMap>

namespace wb::content {

class EmojiModel final : public QAbstractListModel {   // one category, the last used, or search results
    Q_OBJECT
    Q_PROPERTY(int group READ group WRITE setGroup NOTIFY changed)     // -1 = last used
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
public:
    enum Role { Code = Qt::UserRole + 1, Name };
    explicit EmojiModel(ISettings& s) : m_settings(s) {}
    int rowCount(const QModelIndex& p = {}) const override { return p.isValid() ? 0 : count(); }
    QVariant data(const QModelIndex&, int role) const override;
    QHash<int, QByteArray> roleNames() const override { return {{Code, "code"}, {Name, "name"}}; }
    int group() const { return m_group; }
    void setGroup(int);
    QString search() const { return m_search; }
    void setSearch(const QString&);
    int count() const { return int(m_shown.size()); }
    Q_INVOKABLE void refresh();
signals:
    void changed();
private:
    ISettings& m_settings;
    int m_group = 0;
    QString m_search;
    QVector<int> m_shown;
};

struct PageChoice { QVector<int> pages; QString error; };
PageChoice parsePages(const QString& text, int pages);  // "1-3, 7" gives 0, 1, 2, 6. Empty = all

class ContentBackend final : public QObject {
    Q_OBJECT
    Q_PROPERTY(wb::content::EmojiModel* emoji READ emoji CONSTANT)
    Q_PROPERTY(QStringList groups READ groups CONSTANT)
    Q_PROPERTY(QStringList groupIcons READ groupIcons CONSTANT)
public:
    ContentBackend(ContentImport& i, ISettings& s) : m_import(i), m_settings(s), m_emoji(s) {}
    EmojiModel* emoji() { return &m_emoji; }
    QStringList groups() const { return EmojiSet::instance().groups(); }
    QStringList groupIcons() const;                       // codes
    Q_INVOKABLE void remember(const QString& code);
    Q_INVOKABLE bool dropEmoji(const QString& code, QPointF scene);  // false if not over the canvas
    Q_INVOKABLE QVariantMap choosePages(const QString& text, int pages) const;  // count, error
    Q_INVOKABLE void unlock(const QString& path, const QString& password);
    Q_INVOKABLE void addPdf(const QString& path, const QString& pageText, int pages, const QString& password);
signals:
    void unlocked(QString path, int pages);
    void unlockFailed(QString path, QString message);
private:
    ContentImport& m_import;
    ISettings& m_settings;
    EmojiModel m_emoji;
};

}  // namespace wb::content
