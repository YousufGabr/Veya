#include "ContentBackend.h"
#include "EmojiTool.h"
#include <QQuickItem>
#include <QRegularExpression>
#include <QSet>

namespace wb::content {

QVariant EmojiModel::data(const QModelIndex& i, int role) const {
    if (!i.isValid() || i.row() >= count()) return {};
    const Emoji& e = EmojiSet::instance().all()[m_shown[i.row()]];
    return role == Code ? QVariant(e.code) : role == Name || role == Qt::DisplayRole ? QVariant(e.name) : QVariant();
}
void EmojiModel::setGroup(int g) { if (g != m_group) { m_group = g; refresh(); } }
void EmojiModel::setSearch(const QString& s) { if (s != m_search) { m_search = s; refresh(); } }
void EmojiModel::refresh() {
    const EmojiSet& set = EmojiSet::instance();
    QVector<int> now;
    if (!m_search.trimmed().isEmpty()) now = set.search(m_search);
    else if (m_group >= 0) now = set.inGroup(m_group);
    else for (const QString& c : m_settings.recentEmoji()) if (const int i = set.indexOf(c); i >= 0) now << i;
    if (now != m_shown) { beginResetModel(); m_shown = std::move(now); endResetModel(); }
    emit changed();
}

PageChoice parsePages(const QString& text, int pages) {
    PageChoice r;
    const auto limit = [&] {
        if (r.pages.size() > MaxPdfPages) r = {{}, ContentImport::tr("At most %1 pages can be added at once.").arg(MaxPdfPages)};
        return r;
    };
    if (text.trimmed().isEmpty()) {
        for (int i = 0; i < std::min(pages, MaxPdfPages + 1); ++i) r.pages << i;
        return limit();
    }
    static const QRegularExpression part(QStringLiteral("^\\s*(\\d{1,7})\\s*(?:[-\\x{2013}]\\s*(\\d{1,7})\\s*)?$"));
    QSet<int> seen;
    for (const QString& s : text.split(QRegularExpression(QStringLiteral("[,;]")))) {
        if (s.trimmed().isEmpty()) continue;
        const auto m = part.match(s);
        if (!m.hasMatch()) return {{}, ContentImport::tr("Write pages like this: 1-3, 7")};
        const int a = m.captured(1).toInt(), b = m.captured(2).isEmpty() ? a : m.captured(2).toInt();
        if (a < 1 || b < 1 || a > pages || b > pages) return {{}, ContentImport::tr("The file has pages 1 to %1.").arg(pages)};
        for (int k = a; r.pages.size() <= MaxPdfPages; k += a <= b ? 1 : -1) {
            if (!seen.contains(k)) { seen.insert(k); r.pages << k - 1; }
            if (k == b) break;
        }
    }
    if (r.pages.isEmpty()) return {{}, ContentImport::tr("Write pages like this: 1-3, 7")};
    return limit();
}

QStringList ContentBackend::groupIcons() const {
    QStringList out;
    const EmojiSet& set = EmojiSet::instance();
    for (int g = 0; g < set.groups().size(); ++g) { const auto all = set.inGroup(g); out << (all.isEmpty() ? QString() : set.all()[all.first()].code); }
    return out;
}
void ContentBackend::remember(const QString& code) {
    QStringList l = m_settings.recentEmoji();
    l.removeAll(code);
    l.prepend(code);
    m_settings.setRecentEmoji(l.first(std::min<qsizetype>(24, l.size())));
}
bool ContentBackend::dropEmoji(const QString& code, QPointF scene) {
    ToolContext* c = m_import.context();
    if (!c || !c->canvas.item()) return false;
    const QPointF p = c->canvas.item()->mapFromScene(scene);
    if (!c->canvas.item()->contains(p)) return false;
    remember(code);
    addEmoji(c->session, code, c->canvas.toBoard(p));
    return true;
}
QVariantMap ContentBackend::choosePages(const QString& text, int pages) const {
    const PageChoice c = parsePages(text, pages);
    return {{QStringLiteral("count"), int(c.pages.size())}, {QStringLiteral("error"), c.error}};
}
void ContentBackend::unlock(const QString& path, const QString& password) {
    m_import.unlock(path, password, [this, path](int pages, const QString& error) {
        if (error.isEmpty()) emit unlocked(path, pages); else emit unlockFailed(path, error);
    });
}
void ContentBackend::addPdf(const QString& path, const QString& pageText, int pages, const QString& password) {
    const PageChoice c = parsePages(pageText, pages);
    if (c.error.isEmpty() && !c.pages.isEmpty()) m_import.addPdf(path, c.pages, password, m_import.placeFor(path));
}

}  // namespace wb::content
