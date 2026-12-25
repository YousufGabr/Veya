#include "EmojiSet.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <algorithm>

namespace wb::content {
namespace {
QStringList wordsOf(const QString& s) {
    static const QRegularExpression gap(QStringLiteral("[^\\p{L}\\p{N}&!+]+"));
    return s.toLower().split(gap, Qt::SkipEmptyParts);
}
}  // namespace

EmojiSet::EmojiSet() {
    QFile f(QStringLiteral(":/wb/emoji/index.json"));
    if (!f.open(QIODevice::ReadOnly)) { qWarning("The list of emojis is missing"); return; }
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    for (const auto& g : o.value(u"groups").toArray()) m_groups << g.toString();
    const QJsonArray list = o.value(u"emoji").toArray();
    m_all.reserve(list.size());
    for (const auto& v : list) {
        const QJsonObject e = v.toObject();
        Emoji x{e.value(u"code").toString(), e.value(u"name").toString(), {}, e.value(u"group").toInt()};
        x.words = wordsOf(x.name);
        for (const auto& w : e.value(u"words").toArray()) x.words << wordsOf(w.toString());
        m_index.insert(x.code, int(m_all.size()));
        m_all << std::move(x);
    }
}
const EmojiSet& EmojiSet::instance() { static const EmojiSet s; return s; }

QVector<int> EmojiSet::inGroup(int g) const {
    QVector<int> out;
    for (int i = 0; i < m_all.size(); ++i) if (m_all[i].group == g) out << i;
    return out;
}

QVector<int> EmojiSet::search(const QString& text) const {
    const QStringList wanted = wordsOf(text);
    if (wanted.isEmpty()) return {};
    QVector<std::pair<int, int>> found;   // how far from the best match, index
    for (int i = 0; i < m_all.size(); ++i) {
        const Emoji& e = m_all[i];
        const auto nameWords = wordsOf(e.name);
        int worst = 0;
        for (const QString& w : wanted) {
            int rank = 9;
            for (const QString& x : e.words) {
                if (!x.startsWith(w)) continue;
                rank = std::min(rank, (x == w ? 0 : 1) + (nameWords.contains(x) ? 0 : 2));
            }
            worst = std::max(worst, rank);
        }
        if (worst < 9) found << std::pair(worst, i);
    }
    std::sort(found.begin(), found.end());
    QVector<int> out;
    for (const auto& [rank, i] : found) out << i;
    return out;
}

QByteArray EmojiSet::svg(const QString& code) {
    if (code.isEmpty() || code.size() > 64) return {};
    for (QChar c : code)
        if (!((c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f') || c == u'-')) return {};
    QFile f(QStringLiteral(":/wb/emoji/%1.svg").arg(code));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

}  // namespace wb::content
