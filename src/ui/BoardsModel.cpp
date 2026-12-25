#include "BoardsModel.h"
#include <QCollator>
#include <QDateTime>
#include <QLocale>
#include <QTimer>
#include <algorithm>

namespace wb {
Thumbnails& Thumbnails::instance() { static Thumbnails t; return t; }
void Thumbnails::set(const QHash<QString, QByteArray>& v) { const QMutexLocker l(&m_mutex); m_images = v; }
QImage Thumbnails::get(const QString& id) const {
    QByteArray png;
    { const QMutexLocker l(&m_mutex); png = m_images.value(id); }
    return QImage::fromData(png, "PNG");
}

BoardsModel::BoardsModel(IBoardLibrary& l, QObject* parent) : QAbstractListModel(parent), m_library(l) {
    connect(&l, &IBoardLibrary::changed, this, [this] {
        if (!m_active || m_waiting) return;
        m_waiting = true;                  // several changes at once: read only once
        QTimer::singleShot(0, this, [this] { m_waiting = false; reload(); });
    });
    reload();
}
void BoardsModel::setActive(bool a) {
    m_active = a;
    if (a) reload();                       // the board just closed has a new picture
}
void BoardsModel::setSearch(const QString& s) {
    if (s == m_search) return;
    m_search = s;
    arrange();
    emit viewChanged();
}
void BoardsModel::setByName(bool b) {
    if (b == m_byName) return;
    m_byName = b;
    arrange();
    emit viewChanged();
}

void BoardsModel::reload() {
    QHash<QString, QByteArray> images;
    m_all.clear();
    for (const BoardInfo& b : m_library.boards()) {
        Row r{b.id.toString(QUuid::WithoutBraces), b.title, b.modified, {}, b.readOnly};
        if (!b.thumbnail.isEmpty()) {
            images.insert(r.id, b.thumbnail);
            r.thumb = QStringLiteral("image://wbthumb/%1/%2").arg(r.id).arg(
                qHash(b.thumbnail), 0, 16);
        }
        m_all << r;
    }
    Thumbnails::instance().set(images);
    arrange();
}

void BoardsModel::arrange() {
    QVector<Row> next;
    const QString s = m_search.trimmed();
    for (const Row& r : std::as_const(m_all)) if (s.isEmpty() || r.title.contains(s, Qt::CaseInsensitive)) next << r;
    if (m_byName) {
        QCollator c;
        c.setNumericMode(true);
        c.setCaseSensitivity(Qt::CaseInsensitive);
        std::stable_sort(next.begin(), next.end(), [&](const Row& a, const Row& b) { return c.compare(a.title, b.title) < 0; });
    } else {
        std::stable_sort(next.begin(), next.end(), [](const Row& a, const Row& b) { return a.modified > b.modified; });
    }
    // Smallest steps, so that cards move and a title being edited stays open.
    const auto at = [](const QVector<Row>& v, const QString& id) {
        return int(std::find_if(v.begin(), v.end(), [&](const Row& r) { return r.id == id; }) - v.begin());
    };
    for (int i = count() - 1; i >= 0; --i) {
        if (at(next, m_shown[i].id) < next.size()) continue;
        beginRemoveRows({}, i, i);
        m_shown.removeAt(i);
        endRemoveRows();
    }
    for (int i = 0; i < next.size(); ++i) {
        const int old = at(m_shown, next[i].id);
        if (old == m_shown.size()) {
            beginInsertRows({}, i, i);
            m_shown.insert(i, next[i]);
            endInsertRows();
        } else if (old != i) {
            beginMoveRows({}, old, old, {}, i);   // old > i, because everything before i is in place
            m_shown.move(old, i);
            endMoveRows();
        }
        if (m_shown[i] != next[i]) {
            m_shown[i] = next[i];
            emit dataChanged(index(i), index(i));
        }
    }
    emit countChanged();
}

int BoardsModel::indexOf(const QString& id) const {
    for (int i = 0; i < count(); ++i) if (m_shown[i].id == id) return i;
    return -1;
}

QString BoardsModel::dateText(qint64 ms) {
    const QDateTime t = QDateTime::fromMSecsSinceEpoch(ms);
    const QLocale l = QLocale::system();
    const qint64 days = t.date().daysTo(QDate::currentDate());
    if (days == 0) return tr("Today, %1").arg(l.toString(t.time(), QLocale::ShortFormat));
    if (days == 1) return tr("Yesterday, %1").arg(l.toString(t.time(), QLocale::ShortFormat));
    return l.toString(t.date(), QLocale::ShortFormat);
}

QVariant BoardsModel::data(const QModelIndex& i, int role) const {
    if (i.row() < 0 || i.row() >= count()) return {};
    const Row& r = m_shown[i.row()];
    switch (role) {
    case IdRole: return r.id;
    case Qt::DisplayRole:
    case Title: return r.title;
    case Modified: return dateText(r.modified);
    case Thumbnail: return r.thumb;
    case ReadOnly: return r.readOnly;
    default: return {};
    }
}
QHash<int, QByteArray> BoardsModel::roleNames() const {
    return {{IdRole, "boardId"}, {Title, "title"}, {Modified, "modified"}, {Thumbnail, "thumbnail"}, {ReadOnly, "readOnly"}};
}
}  // namespace wb
