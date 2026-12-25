// The bundled emojis: names and search words from assets/emoji/index.json, pictures from the resources.
#pragma once
#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>

namespace wb::content {

struct Emoji {
    QString code, name;
    QStringList words;         // lower case, the name's words included
    int group = 0;
};
class EmojiSet {               // thread-safe: never changes after loading
public:
    static const EmojiSet& instance();
    const QStringList& groups() const { return m_groups; }
    const QVector<Emoji>& all() const { return m_all; }
    int indexOf(const QString& code) const { return m_index.value(code, -1); }
    QVector<int> inGroup(int) const;
    QVector<int> search(const QString&) const;       // every word must match the beginning of one of the emoji's
    static QByteArray svg(const QString& code);      // empty if unknown
private:
    EmojiSet();
    QStringList m_groups;
    QVector<Emoji> m_all;
    QHash<QString, int> m_index;
};

}  // namespace wb::content
