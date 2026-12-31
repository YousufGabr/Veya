#include "Library.h"
#include "Branding.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QSaveFile>
#include <QtConcurrent>

namespace wb {

static const QString Extension = QStringLiteral("." WB_FILE_EXTENSION);
static const QString Filter = QStringLiteral("*." WB_FILE_EXTENSION);
static QString key(const QString& path) { return path.toLower(); }
// For files whose own identity cannot be read or changed. The same for the same place.
static QUuid idFromPath(const QString& path) {
    static const QUuid space = QUuid::fromString(u"{5b0f6c0e-6f43-4c55-9d37-0f7a3f2c6b11}");
    return QUuid::createUuidV5(space, key(path));
}

Library::Stamp Library::Stamp::of(const QString& path) {
    const QFileInfo f(path), log(path + QStringLiteral("-wal"));
    if (!f.exists()) return {};
    return {f.size(), f.lastModified().toMSecsSinceEpoch(), log.exists() ? log.size() : 0,
            log.exists() ? log.lastModified().toMSecsSinceEpoch() : 0, f.isWritable()};
}

Library::Library(const Paths& paths, Settings& settings) : m_paths(paths), m_settings(settings) {
    trash = [](const QString& path) { return QFile::moveToTrash(path); };
    m_scanTimer.setSingleShot(true);
    m_scanTimer.setInterval(250);
    connect(&m_scanTimer, &QTimer::timeout, this, &Library::rescan);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &Library::scanSoon);
    m_lostTimer.setInterval(5000);           // the folder is not there, for example on a drive that is not connected
    connect(&m_lostTimer, &QTimer::timeout, this, [this] { if (QFileInfo::exists(folder())) rescan(); });
    connect(&m_moveWatcher, &QFutureWatcherBase::finished, this, [this] {
        if (m_move && m_move->result.isFinished()) finishMove();   // it may be finished already, and the next one running
    });
}
Library::~Library() { shutdown(); }

QString Library::folder() const {
    const QString f = m_settings.storageFolder();
    return f.isEmpty() ? m_paths.defaultFolder : f;
}
QString Library::backupFolder(QUuid id) const { return m_paths.backups() + u'/' + id.toString(QUuid::WithoutBraces); }
bool Library::isSource(const QString& path) const {
    return std::any_of(m_sources.begin(), m_sources.end(), [&](const QString& s) { return isInside(path, s); });
}
std::shared_ptr<BoardSession> Library::session(QUuid id) const { return m_open.value(id).lock(); }

// ---- reading the folder ----

void Library::ensureScanned() const {
    if (m_scanned) return;
    auto* self = const_cast<Library*>(this);
    self->m_scanned = true;
    self->loadIndex();
    const QDir temp(m_paths.temp());         // left by a crash
    for (const QFileInfo& f : temp.entryInfoList(QDir::Files))
        if (f.lastModified().secsTo(QDateTime::currentDateTime()) > 86400) QFile::remove(f.filePath());
    // Unfinished files of an interrupted run. One that is being written by another copy of the app cannot be removed.
    for (const QFileInfo& f : QDir(folder()).entryInfoList({Filter + QStringLiteral("-moving"), Filter + QStringLiteral("-new"), Filter + QStringLiteral("-restored")}, QDir::Files))
        if (f.fileName().endsWith(QStringLiteral("-moving")) || f.lastModified().secsTo(QDateTime::currentDateTime()) > 86400) QFile::remove(f.filePath());
    // Rescued boards are treated like boards from a folder that is being moved here.
    if (!QDir(m_paths.rescued()).entryList({Filter}, QDir::Files).isEmpty() && !m_sources.contains(m_paths.rescued()))
        self->m_sources << m_paths.rescued();
    self->scan();
    for (const auto& [id, e] : m_entries) if (isSource(e.info.path) && !isInside(e.info.path, m_paths.rescued())) ++self->m_moveTotal;
    QMetaObject::invokeMethod(self, &Library::moveNext, Qt::QueuedConnection);
}

void Library::watch() {
    const QString f = folder();
    const bool there = QFileInfo::exists(f);
    for (const QString& d : m_watcher.directories()) if (!samePath(d, f)) m_watcher.removePath(d);
    if (there && m_watcher.directories().isEmpty()) m_watcher.addPath(f);
    if (there) m_lostTimer.stop(); else if (!m_lostTimer.isActive() && !m_shutdown) m_lostTimer.start();
}

bool Library::scan() {
    if (m_scanning) return false;
    m_scanning = true;
    struct Found { QString path; Stamp stamp; FileInfo info; bool cached = false; qint64 born = 0; };
    QVector<Found> found;
    QHash<QString, QUuid> byPath;
    for (const auto& [id, e] : m_entries) byPath.insert(key(e.info.path), id);

    QStringList folders{folder()};
    folders += m_sources;
    for (const QString& f : folders)
        for (const QFileInfo& i : QDir(f).entryInfoList({Filter}, QDir::Files | QDir::Hidden)) {
            const QString path = f + u'/' + i.fileName();
            if (m_move && samePath(path, m_move->to)) continue;   // still listed at its old place
            Found x{path, {}, {}, false, i.birthTime().toMSecsSinceEpoch()};
            const QUuid old = byPath.value(key(path));
            if (!old.isNull()) {
                const Entry& e = m_entries.at(old);
                x.stamp = session(old) ? e.stamp : Stamp::of(path);
                x.cached = session(old) || x.stamp == e.stamp;
                if (x.cached) x.info = {true, e.info.readOnly, old, e.info.title, e.info.modified, e.info.thumbnail};
            } else x.stamp = Stamp::of(path);
            found << x;
        }
    const QString temp = m_paths.temp();
    const auto inspect = [&temp](Found& x) { if (!x.cached) x.info = inspectFile(x.path, temp); };
    if (std::count_if(found.begin(), found.end(), [](const Found& x) { return !x.cached; }) > 3) QtConcurrent::blockingMap(found, inspect);
    else std::for_each(found.begin(), found.end(), inspect);

    // Files that keep their identity come first: known at this place, then in the folder itself, then the oldest.
    const QString here = folder();
    const auto rank = [&](const Found& x) {
        const bool known = byPath.value(key(x.path)) == x.info.id || m_index.value(key(x.path)).id == x.info.id;
        return (known ? 0 : 2) + (isInside(x.path, here) ? 0 : 1);
    };
    std::stable_sort(found.begin(), found.end(), [&](const Found& a, const Found& b) {
        if (a.info.readable != b.info.readable) return a.info.readable;
        const int x = rank(a), y = rank(b);
        return x != y ? x < y : a.born < b.born;
    });

    std::map<QUuid, Entry> now;
    for (Found& x : found) {
        QUuid id = x.info.id;
        if (!x.info.readable) {                                  // damaged: the index remembers what it was
            const Known k = m_index.value(key(x.path));
            id = k.id;
            if (!k.title.isEmpty()) x.info.title = k.title;
            if (k.modified) x.info.modified = k.modified;
        }
        const auto same = id.isNull() ? now.end() : now.find(id);
        if (same != now.end()) {
            const QString other = same->second.info.path;
            // A move that was interrupted after copying and before removing the original.
            const bool otherIsSource = isSource(other) && !isInside(other, here), thisIsSource = isSource(x.path) && !isInside(x.path, here);
            if (otherIsSource != thisIsSource && !session(id)
                && QFileInfo(other + QStringLiteral("-wal")).size() == QFileInfo(x.path + QStringLiteral("-wal")).size() && sameBytes(other, x.path)) {
                const QString original = otherIsSource ? other : x.path;
                if (QFile::remove(original)) {
                    QFile::remove(original + QStringLiteral("-wal"));
                    if (otherIsSource) { same->second.info.path = x.path; same->second.stamp = x.stamp; }
                    continue;
                }
            }
            // A copy made in Explorer becomes a board of its own.
            id = {};
            if (x.info.readable) {
                const QUuid fresh = newId();
                const QString title = cleanTitle(QFileInfo(x.path).completeBaseName());
                if (changeMeta(x.path, {{QStringLiteral("board_id"), fresh.toString(QUuid::WithoutBraces)}, {QStringLiteral("title"), title}}).isEmpty()) {
                    id = fresh;
                    x.info.title = title;
                    x.stamp = Stamp::of(x.path);
                }
            }
        }
        if (id.isNull()) id = idFromPath(x.path);
        Entry e;
        e.info = {id, x.info.title, x.path, x.info.modified, x.info.thumbnail, x.info.readOnly};
        e.stamp = x.stamp;
        now.insert_or_assign(id, e);
    }
    // Open boards stay in the list, even when their drive is gone.
    for (const auto& [id, e] : m_entries) if (session(id) && !now.contains(id)) now.emplace(id, e);

    bool different = now.size() != m_entries.size();
    for (auto a = now.begin(), b = m_entries.begin(); !different && a != now.end(); ++a, ++b) {
        const BoardInfo &x = a->second.info, &y = b->second.info;
        different = x.id != y.id || x.title != y.title || x.path != y.path || x.modified != y.modified || x.readOnly != y.readOnly
                 || x.thumbnail != y.thumbnail;
    }
    m_entries = std::move(now);
    // Sources are done when they are empty. One that cannot be reached at the moment is kept.
    const auto before = m_sources;
    m_sources.removeIf([](const QString& s) { const QDir d(s); return d.exists() && d.entryList({Filter}, QDir::Files | QDir::Hidden).isEmpty(); });
    if (m_sources != before) saveMoves();
    // Removed only when nothing at all is left in it.
    if (before.contains(m_paths.oldFolder) && !m_sources.contains(m_paths.oldFolder)) QDir().rmdir(m_paths.oldFolder);
    saveIndex();
    watch();
    m_scanning = false;
    return different;
}

void Library::rescan() {
    if (m_shutdown) return;
    ensureScanned();
    if (scan()) emit changed();
    if (!m_move) moveNext();
}

void Library::refresh(QUuid id, const QString& path) {
    const FileInfo f = inspectFile(path, m_paths.temp());
    if (!QFileInfo::exists(path)) { m_entries.erase(id); return; }
    Entry& e = m_entries[id];
    const BoardInfo old = e.info;
    e.info = {id, f.readable ? f.title : old.title.isEmpty() ? f.title : old.title, path, f.modified, f.thumbnail, f.readOnly};
    e.stamp = Stamp::of(path);
    saveIndex();
}

QVector<BoardInfo> Library::boards() const {
    ensureScanned();
    QVector<BoardInfo> out;
    for (const auto& [id, e] : m_entries) {
        if (m_removed.contains(id)) continue;
        BoardInfo i = e.info;
        if (const auto s = session(id)) { i.title = s->title(); i.modified = s->modified(); i.thumbnail = s->thumbnail(); }
        out << i;
    }
    std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.modified > b.modified; });
    return out;
}

// ---- the index: what is known about files that cannot be read at the moment ----

void Library::loadIndex() {
    const auto read = [](const QString& path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
    };
    for (const QJsonValue& v : read(m_paths.indexFile())["boards"].toArray()) {
        const QJsonObject o = v.toObject();
        const Known k{QUuid::fromString(o["id"].toString()), cleanTitle(o["title"].toString()), qint64(o["modified"].toDouble())};
        if (!k.id.isNull()) m_index.insert(key(m_paths.fromStored(o["file"].toString())), k);
    }
    for (const QJsonValue& v : read(m_paths.moveFile())["from"].toArray())
        if (const QString s = m_paths.fromStored(v.toString()); !s.isEmpty() && !samePath(s, folder())) m_sources << s;
    // The default folder had another name in earlier versions. Its boards come here like those of any folder that is being
    // moved: in the list from the start, copied, compared, and only then removed there. A folder the user chose stays.
    const QString& old = m_paths.oldFolder;
    if (!old.isEmpty() && m_settings.storageFolder().isEmpty() && !samePath(old, folder()) && !m_sources.contains(old, Qt::CaseInsensitive)
        && !QDir(old).entryList({Filter}, QDir::Files | QDir::Hidden).isEmpty()) {
        QDir().mkpath(folder());                                 // if this fails, they stay there and can still be used
        m_sources << old;
    }
}
static bool writeJson(const QString& path, const QByteArray& json) {
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(json) == json.size() && f.commit();
}
void Library::saveIndex() {
    QJsonArray a;
    m_index.removeIf([](const auto& i) { return QFileInfo::exists(i.key().left(i.key().lastIndexOf(u'/'))); });   // others: drive not connected
    for (auto it = m_index.cbegin(); it != m_index.cend(); ++it)
        a << QJsonObject{{"id", it->id.toString(QUuid::WithoutBraces)}, {"file", m_paths.toStored(it.key())},
                         {"title", it->title}, {"modified", double(it->modified)}};
    for (const auto& [id, e] : m_entries) {
        a << QJsonObject{{"id", id.toString(QUuid::WithoutBraces)}, {"file", m_paths.toStored(e.info.path)},
                         {"title", e.info.title}, {"modified", double(e.info.modified)}};
        m_index.insert(key(e.info.path), {id, e.info.title, e.info.modified});
    }
    const QByteArray json = QJsonDocument(QJsonObject{{"boards", a}}).toJson();
    if (json == m_savedIndex) return;
    if (writeJson(m_paths.indexFile(), json)) m_savedIndex = json;
}
bool Library::saveMoves() {
    QJsonArray a;
    for (const QString& s : m_sources) if (!samePath(s, m_paths.rescued())) a << m_paths.toStored(s);
    if (a.isEmpty()) return !QFile::exists(m_paths.moveFile()) || QFile::remove(m_paths.moveFile());
    return writeJson(m_paths.moveFile(), QJsonDocument(QJsonObject{{"from", a}}).toJson());
}

// ---- boards ----

bool Library::makeFolder(QString& error) {
    if (QDir().mkpath(folder())) { watch(); return true; }
    error = tr("The folder %1 cannot be used.").arg(QDir::toNativeSeparators(folder()));
    return false;
}

Result<QUuid> Library::create(const QString& title, const BoardStyle& style, const QVector<PenProfile>& pens) {
    BoardSnapshot s;
    s.title = title; s.style = style; s.pens = pens;
    return add(s, {});
}

Result<QUuid> Library::add(const BoardSnapshot& in, const AssetMap& assets, const QByteArray& thumbnail) {
    ensureScanned();
    for (auto it = assets.cbegin(); it != assets.cend(); ++it)
        if (QCryptographicHash::hash(it->first, QCryptographicHash::Sha256) != it.key()) return {{}, tr("The content of the board is damaged.")};
    BoardSnapshot s = in;
    if (s.boardId.isNull() || m_entries.contains(s.boardId)) s.boardId = newId();
    s.title = cleanTitle(s.title);
    if (s.title.isEmpty()) s.title = tr("Untitled board");
    if (s.pens.isEmpty()) s.pens = m_settings.defaultPens();
    if (s.pens.size() > MaxPens) s.pens.resize(MaxPens);
    if (s.view.zoom < MinZoom || s.view.zoom > MaxZoom) s.view.zoom = 1;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (s.created <= 0) s.created = now;
    s.modified = now;                                            // newest first: a new board is found at the top
    QByteArray safeThumb;
    if (!thumbnail.isEmpty()) {
        if (const QImage img = QImage::fromData(thumbnail); !img.isNull()) safeThumb = encodeThumbnail(img);
    }
    QString error;
    if (!makeFolder(error)) return {{}, error};
    const QString path = unusedPath(folder(), fileNameFor(s.title, folder()));
    error = writeBoardFile(path, s, [&](const AssetHash& h) { const auto a = assets.value(h); return std::pair(a.first, a.second); }, safeThumb, false);
    if (!error.isEmpty()) return {{}, tr("The board could not be saved. %1").arg(error)};
    refresh(s.boardId, path);
    emit changed();
    return {s.boardId, {}};
}

Result<QUuid> Library::replace(QUuid existingId, const BoardSnapshot& in, const AssetMap& assets, const QByteArray& thumbnail) {
    ensureScanned();
    if (existingId.isNull() || m_removed.contains(existingId)) return {{}, tr("This board no longer exists.")};
    if (session(existingId)) return {{}, tr("This board is open. Close it first.")};
    finishMoveOf(existingId);
    const auto e = m_entries.find(existingId);
    if (e == m_entries.end()) return {{}, tr("This board no longer exists.")};
    for (auto it = assets.cbegin(); it != assets.cend(); ++it)
        if (QCryptographicHash::hash(it->first, QCryptographicHash::Sha256) != it.key()) return {{}, tr("The content of the board is damaged.")};
    const QString path = e->second.info.path;
    if (QFileInfo::exists(path) && isInUse(path)) return {{}, tr("This board is open in another window of the app.")};
    BoardSnapshot s = in;
    s.boardId = existingId;
    s.title = cleanTitle(s.title);
    if (s.title.isEmpty()) s.title = tr("Untitled board");
    if (s.pens.isEmpty()) s.pens = m_settings.defaultPens();
    if (s.pens.size() > MaxPens) s.pens.resize(MaxPens);
    if (s.view.zoom < MinZoom || s.view.zoom > MaxZoom) s.view.zoom = 1;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (s.created <= 0) s.created = now;
    s.modified = now;
    QByteArray safeThumb;
    if (!thumbnail.isEmpty()) {
        if (const QImage img = QImage::fromData(thumbnail); !img.isNull()) safeThumb = encodeThumbnail(img);
    }
    const QString error = writeBoardFile(path, s, [&](const AssetHash& h) { const auto a = assets.value(h); return std::pair(a.first, a.second); }, safeThumb, true);
    if (!error.isEmpty()) return {{}, tr("The board could not be saved. %1").arg(error)};
    QFile::remove(path + QStringLiteral("-wal"));
    QFile::remove(path + QStringLiteral("-shm"));
    refresh(existingId, path);
    renameFile(existingId, s.title);
    emit changed();
    return {existingId, {}};
}

Result<QUuid> Library::openFile(const QString& given) {
    ensureScanned();
    const QString path = normalized(given);
    if (!QFileInfo(path).isFile()) return {{}, tr("The file does not exist.")};
    if (scan()) emit changed();
    const auto at = [this](const QString& p) -> QUuid {
        for (const auto& [id, e] : m_entries) if (samePath(e.info.path, p)) return id;
        return {};
    };
    if (const QUuid id = at(path); !id.isNull()) return {id, {}};
    const FileInfo f = inspectFile(path, m_paths.temp());
    if (!f.readable) return {{}, tr("This file is damaged, or it is not a board.")};
    if (const auto e = m_entries.find(f.id); e != m_entries.end() && !m_removed.contains(f.id) && e->second.info.modified >= f.modified) return {f.id, {}};
    QString error;
    if (!makeFolder(error)) return {{}, error};
    const QString to = unusedPath(folder(), fileNameFor(f.title, folder()));
    const QString log = QStringLiteral("-wal");
    // The log first: without its board it means nothing, but a board without its log would lack the last changes.
    if ((hasLog(path) && !QFile::copy(path + log, to + log)) || !QFile::copy(path, to + QStringLiteral("-new")) || !QFile::rename(to + QStringLiteral("-new"), to)) {
        QFile::remove(to + log);
        QFile::remove(to + QStringLiteral("-new"));
        return {{}, tr("The board could not be copied into the folder of the app.")};
    }
    QFile::setPermissions(to, QFile::permissions(to) | QFile::WriteOwner | QFile::WriteUser);
    scan();                                                      // gives it an id of its own if necessary
    emit changed();
    const QUuid id = at(to);
    return id.isNull() ? Result<QUuid>{{}, tr("The board could not be copied into the folder of the app.")} : Result<QUuid>{id, {}};
}

OpenResult Library::open(QUuid id) {
    ensureScanned();
    if (m_removed.contains(id)) return {nullptr, OpenProblem::Missing, tr("This board no longer exists.")};
    if (session(id)) return {nullptr, OpenProblem::InUse, tr("This board is already open.")};
    finishMoveOf(id);
    if (const auto e = m_entries.find(id); e == m_entries.end() || !QFileInfo::exists(e->second.info.path)) {
        if (scan()) emit changed();                              // renamed or moved in Explorer a moment ago?
        if (!m_entries.contains(id)) return {nullptr, OpenProblem::Missing, tr("This board no longer exists.")};
    }
    const Entry e = m_entries.at(id);
    auto s = std::make_shared<BoardSession>(id, e.info.path, m_paths.temp(), backupFolder(id));
    const OpenedFile r = s->open(m_settings.defaultPens());
    if (r.problem != OpenProblem::None) {
        QString error = r.error;
        if (r.problem == OpenProblem::Damaged) {
            if (const auto t = newestBackup(id))
                error += u' ' + tr("There is a backup from %1.").arg(QLocale().toString(QDateTime::fromMSecsSinceEpoch(*t), QLocale::ShortFormat));
            else error += u' ' + tr("There is no backup of it.");
        }
        return {nullptr, r.problem, error};
    }
    s->setThumbnailFromFile(e.info.thumbnail);
    const QPointer<Library> self(this);
    s->setCallbacks([self](BoardSession& b) { return self && self->rescue(b); },
                    [self](const BoardSession& b) { if (self) self->closed(b); });
    m_open.insert(id, s);
    return {s, OpenProblem::None, r.error};
}

// The last changes of a board cannot be written, and it is being closed.
bool Library::rescue(BoardSession& s) {
    const QString where = m_paths.rescued();
    QDir().mkpath(where);
    const QString title = tr("%1 (rescued)").arg(s.title()), path = unusedPath(where, fileNameFor(title, where));
    const QUuid id = newId();
    int missing = 0;
    const QString error = s.writeComplete(path, id, title, false, &missing);
    if (!error.isEmpty()) {
        emit failed(tr("The last changes to \"%1\" could not be saved. %2").arg(s.title(), error));
        return false;
    }
    if (!m_sources.contains(where)) m_sources << where;
    m_notMoved.insert(key(path));                                // to the chosen folder at the next start
    refresh(id, path);
    emit failed(missing ? tr("\"%1\" could not be saved in its place. It is now in the list as \"%2\", but %3 pictures are missing.").arg(s.title(), title).arg(missing)
                        : tr("\"%1\" could not be saved in its place. The complete board is in the list as \"%2\".").arg(s.title(), title));
    return true;
}

void Library::closed(const BoardSession& s) {
    const QUuid id = s.boardId();
    m_open.remove(id);
    refresh(id, s.path());
    if (s.titleChangedHere()) renameFile(id, s.title());
    // The folder was changed meanwhile, without moving the boards.
    if (!isInside(s.path(), folder()) && !isSource(s.path())) { m_entries.erase(id); saveIndex(); }
    if (m_shutdown) return;
    emit changed();
    if (!m_move) QMetaObject::invokeMethod(this, &Library::moveNext, Qt::QueuedConnection);
}

bool Library::rename(QUuid id, const QString& text) {
    ensureScanned();
    const QString title = cleanTitle(text);
    if (title.isEmpty() || !m_entries.contains(id) || m_removed.contains(id)) return false;
    if (const auto s = session(id)) {
        if (s->readOnly()) return false;
        s->setTitle(title);                                      // the file gets its name when the board is closed
        m_entries.at(id).info.title = title;
        emit changed();
        return true;
    }
    finishMoveOf(id);
    const QString path = m_entries.at(id).info.path;
    if (m_entries.at(id).info.title == title) return true;
    if (const QString e = changeMeta(path, {{QStringLiteral("title"), title}}); !e.isEmpty()) {
        qWarning("Not renamed: %s", qPrintable(e));
        return false;
    }
    refresh(id, path);
    renameFile(id, title);
    emit changed();
    return true;
}

void Library::renameFile(QUuid id, const QString& title) {
    const auto e = m_entries.find(id);
    if (e == m_entries.end() || hasLog(e->second.info.path)) return;
    const QString from = e->second.info.path, dir = from.left(from.lastIndexOf(u'/')), name = fileNameFor(title, dir);
    if (from.mid(dir.size() + 1) == name + Extension) return;
    const QString to = unusedPath(dir, name, from);
    if (!replaceFile(from, to, false).isEmpty()) return;         // only the file name is out of date
    e->second.info.path = to;
    e->second.stamp = Stamp::of(to);
    saveIndex();
}

// ---- removing ----

void Library::remove(QUuid id) {
    ensureScanned();
    if (!m_entries.contains(id) || m_removed.contains(id)) return;
    auto t = std::make_shared<QTimer>();
    t->setSingleShot(true);
    connect(t.get(), &QTimer::timeout, this, [this, id] { tryRemove(id); });
    t->start(removeDelayMs);
    m_removed.insert(id, t);
    emit changed();
}
void Library::undoRemove(QUuid id) {
    if (const auto t = m_removed.take(id)) { t->stop(); emit changed(); }
}
void Library::tryRemove(QUuid id) {
    const auto t = m_removed.value(id);
    if (!t) return;
    if (session(id)) { t->start(1000); return; }                 // still being closed
    const auto keep = t;                                         // this runs inside the timer
    QMetaObject::invokeMethod(this, [this, keep] { if (scan()) emit changed(); }, Qt::QueuedConnection);
    if (!finishRemove(id)) emit changed();
}
bool Library::finishRemove(QUuid id) {
    finishMoveOf(id);
    m_removed.remove(id);
    const auto e = m_entries.find(id);
    if (e == m_entries.end()) return true;
    const QString path = e->second.info.path, title = e->second.info.title, log = path + QStringLiteral("-wal");
    if (QFileInfo::exists(path) && !trash(path)) {
        emit failed(tr("\"%1\" could not be moved to the Recycle Bin.").arg(title));
        return false;
    }
    if (hasLog(path)) trash(log); else QFile::remove(log);
    m_entries.erase(e);
    saveIndex();
    return true;
}

// ---- moving to another folder ----

void Library::setFolder(const QString& f, bool moveBoards) {
    const QString to = normalized(f), from = folder();
    if (to.isEmpty()) return;
    if (samePath(to, from)) { ensureScanned(); return; }
    if (!QDir().mkpath(to) || !QTemporaryFile(to + QStringLiteral("/XXXXXX.tmp")).open()) {
        emit failed(tr("The folder %1 cannot be used.").arg(QDir::toNativeSeparators(to)));
        return;
    }
    // Without moving, the old folder need not be read at all.
    if (moveBoards) ensureScanned();
    else if (!m_scanned) { m_scanned = true; loadIndex(); }
    finishMove(false);
    m_sources.removeIf([&](const QString& s) { return samePath(s, to); });
    if (moveBoards && !m_sources.contains(from, Qt::CaseInsensitive)) m_sources << from;
    m_notMoved.clear();
    // First the note about the move, then the setting: if this is interrupted, no board disappears from the list.
    if (!saveMoves() && moveBoards) {
        m_sources.removeIf([&](const QString& s) { return samePath(s, from); });
        emit failed(tr("The boards could not be moved, because nothing can be written to %1.").arg(QDir::toNativeSeparators(m_paths.data)));
        return;
    }
    m_settings.setStorageFolder(samePath(to, m_paths.defaultFolder) ? QString() : to);
    m_settings.save();
    scan();
    m_moveDone = m_moveTotal = 0;
    for (const auto& [id, e] : m_entries) if (isSource(e.info.path) && !isInside(e.info.path, m_paths.rescued())) ++m_moveTotal;
    emit changed();
    moveNext();
}

void Library::moveNext() {
    if (m_move || m_shutdown || m_sources.isEmpty() || !QFileInfo::exists(folder())) return;
    for (const auto& [id, e] : m_entries) {
        const QString path = e.info.path;
        if (!isSource(path) || isInside(path, folder()) || session(id) || m_removed.contains(id) || m_notMoved.contains(key(path))) continue;
        const QString name = QFileInfo(path).completeBaseName(), to = unusedPath(folder(), name);
        m_move = Move{id, path, to, QtConcurrent::run([path, to] { return moveBoardFile(path, to); })};
        m_moveWatcher.setFuture(m_move->result);
        return;
    }
    if (scan()) emit changed();                                  // nothing left: forgets empty folders
}

void Library::finishMove(bool andContinue) {
    if (!m_move) return;
    const Move m = *m_move;
    const MoveResult r = m.result.result();                      // waits if necessary
    m_move.reset();
    if (r.ok) {
        const auto e = m_entries.find(m.id);
        if (e != m_entries.end()) { e->second.info.path = m.to; e->second.stamp = Stamp::of(m.to); saveIndex(); }
    } else {
        m_notMoved.insert(key(m.from));
        const auto e = m_entries.find(m.id);
        const QString title = e == m_entries.end() ? QFileInfo(m.from).completeBaseName() : e->second.info.title;
        emit failed(tr("\"%1\" stays in the old folder for now. %2").arg(title, r.inUse ? tr("It is open in another program.") : r.error));
    }
    if (m_moveTotal && !isInside(m.from, m_paths.rescued())) {
        m_moveDone = std::min(m_moveDone + 1, m_moveTotal);
        emit folderProgress(m_moveDone, m_moveTotal);
    }
    if (andContinue) moveNext();
}
void Library::finishMoveOf(QUuid id) { if (m_move && m_move->id == id) finishMove(); }

// ---- backups ----

QString Library::newestIntactBackup(QUuid id) const {
    const QDir d(backupFolder(id));
    for (const QString& f : d.entryList({Filter}, QDir::Files, QDir::Name | QDir::Reversed))
        if (isIntact(d.filePath(f))) return d.filePath(f);
    return {};
}
std::optional<qint64> Library::newestBackup(QUuid id) const {
    const QString p = newestIntactBackup(id);
    return p.isEmpty() ? std::nullopt : std::optional(QFileInfo(p).lastModified().toMSecsSinceEpoch());
}
Result<QUuid> Library::restoreBackup(QUuid id) {
    ensureScanned();
    if (session(id)) return {{}, tr("This board is open. Close it first.")};
    finishMoveOf(id);
    const auto e = m_entries.find(id);
    if (e == m_entries.end()) return {{}, tr("This board no longer exists.")};
    const QString backup = newestIntactBackup(id), path = e->second.info.path;
    if (backup.isEmpty()) return {{}, tr("There is no backup of this board.")};
    if (QFileInfo::exists(path) && isInUse(path)) return {{}, tr("This board is open in another window of the app.")};
    // The new file is complete before the damaged one is touched, and both change places in one step.
    const QString fresh = path + QStringLiteral("-restored");
    QString error = copyVerified(backup, fresh);
    if (error.isEmpty()) {
        const QString base = path.chopped(Extension.size()) + QStringLiteral(" (damaged %1)").arg(QDate::currentDate().toString(Qt::ISODate));
        QString kept = base + Extension + QStringLiteral("-damaged");
        for (int i = 2; QFileInfo::exists(kept); ++i) kept = base + QStringLiteral(" (%1)").arg(i) + Extension + QStringLiteral("-damaged");
        const QString log = path + QStringLiteral("-wal");       // must not be applied to the restored file
        if (QFileInfo::exists(log)) error = replaceFile(log, kept + QStringLiteral("-wal"), false);
        if (error.isEmpty()) error = QFileInfo::exists(path) ? exchangeFile(fresh, path, kept) : replaceFile(fresh, path, false);
    }
    if (!error.isEmpty()) { QFile::remove(fresh); return {{}, tr("The backup could not be restored. %1").arg(error)}; }
    refresh(id, path);
    emit changed();
    return {id, {}};
}

void Library::shutdown() {
    if (m_shutdown) return;
    m_shutdown = true;                                           // boards not moved yet follow at the next start
    m_scanTimer.stop();
    m_lostTimer.stop();
    finishMove(false);
    for (const QUuid& id : m_removed.keys()) if (!session(id)) finishRemove(id);
    for (const auto& w : std::as_const(m_open)) if (const auto s = w.lock()) s->flush(10000);
    m_settings.save();
}

}  // namespace wb
