#include "BoardFile.h"
#include "Branding.h"
#include "Paths.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlError>
#include <QUrl>
#include <QtConcurrent>
#include <atomic>
#include <cmath>
#include <qt_windows.h>

namespace wb {
namespace {

QString tr(const char* s) { return QCoreApplication::translate("Storage", s); }
QString damagedText() { return tr("This board is damaged and cannot be opened."); }
QString newerText() { return tr("This board was made with a newer version of the app. It can be viewed, but not changed."); }
QString protectedText() { return tr("This file is write-protected. The board can be viewed, but not changed."); }
QString inUseText() { return tr("This board is already open in another window of the app."); }

QString describe(int code, const QString& detail) {
    switch (code & 0xff) {
    case Full: return tr("There is no space left on the drive.");
    case Busy: return inUseText();
    case ReadOnlyFile: return tr("The file is write-protected.");
    case IoError: case CantOpen: return tr("The file cannot be reached. Was the drive removed?");
    case Corrupt: case NotADatabase: return tr("The file is damaged.");
    default: return detail;
    }
}

const char* const Tables[] = {
    "CREATE TABLE IF NOT EXISTS meta (key TEXT PRIMARY KEY, value) WITHOUT ROWID",
    "CREATE TABLE IF NOT EXISTS objects (id BLOB PRIMARY KEY, type INTEGER NOT NULL, z BLOB NOT NULL,"
    " x0 REAL, y0 REAL, x1 REAL, y1 REAL, revision INTEGER NOT NULL, modified INTEGER NOT NULL,"
    " payload BLOB NOT NULL) WITHOUT ROWID",
    "CREATE TABLE IF NOT EXISTS assets (hash BLOB PRIMARY KEY, mime TEXT NOT NULL, size INTEGER NOT NULL, data BLOB NOT NULL)",
    "CREATE TABLE IF NOT EXISTS thumb (id INTEGER PRIMARY KEY CHECK (id = 1), png BLOB)",
};
bool createTables(Db& db) {
    for (const char* t : Tables) if (!db.exec(QLatin1String(t))) return false;
    return true;
}
// Upgrades[n] turns version n into n + 1, inside the transaction of openBoardFile.
bool (*const Upgrades[FormatVersion])(Db&) = {createTables};

bool putMeta(Db& db, const QString& key, const QVariant& v) {
    return db.exec(QStringLiteral("INSERT OR REPLACE INTO meta (key, value) VALUES (?, ?)"), {key, v});
}
QVariant meta(Db& db, const char* key) {
    return db.value(QStringLiteral("SELECT value FROM meta WHERE key = ?"), {QString::fromLatin1(key)});
}

// Opens a file that is only read. A log left by a crash is taken into account through a copy.
bool openForReading(Db& db, const QString& path, const QString& temp, TempCopy& copy, qint64 largest) {
    if (hasLog(path) && QFileInfo(path).size() <= largest && copy.make(path, temp)) {
        if (db.open(copy.path, Db::ReadWrite) && db.exec(QStringLiteral("PRAGMA locking_mode=EXCLUSIVE"))
            && db.value(QStringLiteral("PRAGMA application_id")).toInt() == AppFileId && !db.code())
            return true;
        db.close();
    }
    return db.open(path, Db::Immutable);
}

bool passesCheck(Db& db) {
    return db.value(QStringLiteral("PRAGMA application_id")).toInt() == AppFileId
        && db.value(QStringLiteral("PRAGMA quick_check(1)")).toString() == QStringLiteral("ok")
        // Boards contain no program code. A foreign file with some is not opened.
        && db.value(QStringLiteral("SELECT count(*) FROM sqlite_master WHERE type IN ('trigger', 'view')")).toInt() == 0
        && !db.code();
}

// The check does not notice when only the unused or the last bytes of the last page are missing.
bool hasFullLength(Db& db, const QString& path) {
    return hasLog(path) || QFileInfo(path).size() >= db.value(QStringLiteral("PRAGMA page_count")).toLongLong()
                                                   * db.value(QStringLiteral("PRAGMA page_size")).toLongLong();
}

HANDLE openHandle(const QString& path, DWORD access, DWORD share, DWORD how = OPEN_EXISTING) {
    const QString n = QDir::toNativeSeparators(path);
    return CreateFileW(reinterpret_cast<const wchar_t*>(n.utf16()), access, share, nullptr, how, FILE_ATTRIBUTE_NORMAL, nullptr);
}
struct Handle {
    HANDLE h = INVALID_HANDLE_VALUE;
    explicit Handle(HANDLE x) : h(x) {}
    Handle(const Handle&) = delete;
    ~Handle() { close(); }
    void close() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); h = INVALID_HANDLE_VALUE; }
    explicit operator bool() const { return h != INVALID_HANDLE_VALUE; }
};
const wchar_t* native(QString& s) { s = QDir::toNativeSeparators(s); return reinterpret_cast<const wchar_t*>(s.utf16()); }
QString lastError() { return qt_error_string(int(GetLastError())); }

QByteArray hashOf(HANDLE h, HANDLE copyTo, QString& error) {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray buffer(1 << 20, Qt::Uninitialized);
    for (;;) {
        DWORD n = 0, w = 0;
        if (!ReadFile(h, buffer.data(), DWORD(buffer.size()), &n, nullptr)) { error = lastError(); return {}; }
        if (!n) return hash.result();
        hash.addData(QByteArrayView(buffer.constData(), n));
        if (copyTo != INVALID_HANDLE_VALUE && (!WriteFile(copyTo, buffer.constData(), n, &w, nullptr) || w != n)) {
            error = lastError();
            return {};
        }
    }
}
QString copyFrom(HANDLE source, const QString& to) {
    QString error;
    QByteArray expected;
    {
        Handle out(openHandle(to, GENERIC_WRITE, 0, CREATE_ALWAYS));
        if (!out) return lastError();
        expected = hashOf(source, out.h, error);
        if (error.isEmpty() && !FlushFileBuffers(out.h)) error = lastError();
    }
    if (error.isEmpty()) {
        Handle in(openHandle(to, GENERIC_READ, FILE_SHARE_READ));
        if (!in) error = lastError();
        else if (hashOf(in.h, INVALID_HANDLE_VALUE, error) != expected && error.isEmpty())
            error = tr("The copy differs from the original.");
    }
    if (!error.isEmpty()) QFile::remove(to);
    return error;
}
bool removeOpenFile(HANDLE h, const QString& path) {
    QString p = path;
    const wchar_t* w = native(p);
    const DWORD a = GetFileAttributesW(w);
    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_READONLY)) SetFileAttributesW(w, a & ~DWORD(FILE_ATTRIBUTE_READONLY));
    FILE_DISPOSITION_INFO d{TRUE};
    return SetFileInformationByHandle(h, FileDispositionInfo, &d, sizeof d);
}

}  // namespace

// ---- connection ----

bool Db::open(const QString& path, Mode mode) {
    close();
    static std::atomic<quint64> counter{0};
    m_name = QStringLiteral("wboard-%1").arg(++counter);
    QSqlDatabase d = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_name);
    const QString p = QDir::fromNativeSeparators(path);
    QString uri = QStringLiteral("file://") + (p.startsWith(u'/') ? QString() : QStringLiteral("/"))
        + QString::fromLatin1(QUrl::toPercentEncoding(p, "/:"));
    uri += mode == Create ? QStringLiteral("?mode=rwc") : mode == ReadWrite ? QStringLiteral("?mode=rw")
         : mode == ReadOnly ? QStringLiteral("?mode=ro") : QStringLiteral("?mode=ro&immutable=1");
    d.setDatabaseName(uri);
    d.setConnectOptions(QStringLiteral("QSQLITE_OPEN_URI;QSQLITE_BUSY_TIMEOUT=300")
                        + (mode == ReadOnly || mode == Immutable ? QStringLiteral(";QSQLITE_OPEN_READONLY") : QString()));
    m_code = 0; m_error.clear();
    if (!d.open()) {
        keep(d.lastError());
        d = {};
        const int code = m_code;
        const QString error = m_error;
        close();
        m_code = code; m_error = error;
        return false;
    }
    return exec(QStringLiteral("PRAGMA temp_store=MEMORY")) && exec(QStringLiteral("PRAGMA trusted_schema=OFF"))
        && exec(QStringLiteral("PRAGMA cell_size_check=ON"));
}
void Db::close() {
    if (m_name.isEmpty()) return;
    { QSqlDatabase d = QSqlDatabase::database(m_name, false); if (d.isOpen()) d.close(); }
    QSqlDatabase::removeDatabase(m_name);
    m_name.clear();
}
void Db::keep(const QSqlError& e) {
    const int code = e.nativeErrorCode().toInt();
    setError(code ? code : 1, e.text());
}
void Db::setError(int code, const QString& detail) { m_code = code; m_error = describe(code, detail); }
QSqlQuery Db::prepare(const QString& sql) {
    QSqlQuery q(QSqlDatabase::database(m_name, false));
    q.setForwardOnly(true);
    m_code = 0; m_error.clear();
    if (!q.prepare(sql)) keep(q.lastError());
    return q;
}
bool Db::run(QSqlQuery& q, const QVariantList& values) {
    for (qsizetype i = 0; i < values.size(); ++i) q.bindValue(int(i), values[i]);
    m_code = 0; m_error.clear();
    if (q.exec()) return true;
    keep(q.lastError());
    return false;
}
bool Db::exec(const QString& sql, const QVariantList& values) {
    QSqlQuery q = prepare(sql);
    return !m_code && run(q, values);
}
QVariant Db::value(const QString& sql, const QVariantList& values) {
    QSqlQuery q = prepare(sql);
    if (m_code || !run(q, values)) return {};
    if (q.next()) return q.value(0);
    if (q.lastError().isValid()) keep(q.lastError());
    return {};
}

// ---- content ----

QVariant blob(const QByteArray& b) { return b.isNull() ? QByteArray("") : b; }

QByteArray encodeView(const Viewport& v) {
    return QCborValue(QCborMap{{0, v.center.x()}, {1, v.center.y()}, {2, v.zoom}}).toCbor();
}
Viewport decodeView(const QByteArray& b) {
    const QCborMap m = QCborValue::fromCbor(b).toMap();
    const double x = m[0].toDouble(), y = m[1].toDouble(), z = m[2].toDouble(1);
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || std::abs(x) > 1e12 || std::abs(y) > 1e12) return {};
    return {{x, y}, std::clamp(z, MinZoom, MaxZoom)};
}
QByteArray encodeThumbnail(const QImage& i) {
    if (i.isNull()) return {};
    QByteArray png;
    QBuffer f(&png);
    const QImage small = i.width() > 800 || i.height() > 800
        ? i.scaled(800, 800, Qt::KeepAspectRatio, Qt::SmoothTransformation) : i;
    small.save(&f, "PNG");
    return png;
}

QString writeObjectSql() {
    return QStringLiteral("INSERT OR REPLACE INTO objects (id, type, z, x0, y0, x1, y1, revision, modified, payload)"
                          " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
}
bool writeObject(Db& db, QSqlQuery& q, const Object& o) {
    const QRectF r = worldBounds(o);
    return db.run(q, {o.id.toRfc4122(), int(o.type()), blob(o.z), r.left(), r.top(), r.right(), r.bottom(),
                      qint64(o.revision), o.modified, encodeObject(o)});
}
QSet<AssetHash> usedAssets(const QVector<ObjectPtr>& objects) {
    QSet<AssetHash> s;
    for (const auto& o : objects) {
        if (const auto* i = o->as<ImageData>()) s.insert(i->asset);
        else if (const auto* p = o->as<PdfPageData>()) s.insert(p->asset);
    }
    return s;
}

QString writeBoardFile(const QString& path, const BoardSnapshot& s, const AssetSource& source, const QByteArray& thumbnail,
                       bool replace, int* missingAssets) {
    const QString temp = path + QStringLiteral("-new");
    QFile::remove(temp);
    QString error;
    {
        Db db;
        const auto write = [&] {
            // Nobody sees the file before it is complete and flushed, so it needs no journal.
            for (const char* p : {"PRAGMA auto_vacuum=INCREMENTAL", "PRAGMA journal_mode=OFF", "PRAGMA synchronous=OFF", "BEGIN"})
                if (!db.exec(QLatin1String(p))) return false;
            if (!createTables(db) || !db.exec(QStringLiteral("PRAGMA application_id=%1").arg(AppFileId))
                || !db.exec(QStringLiteral("PRAGMA user_version=%1").arg(FormatVersion))) return false;
            if (!putMeta(db, QStringLiteral("board_id"), s.boardId.toString(QUuid::WithoutBraces))
                || !putMeta(db, QStringLiteral("title"), s.title) || !putMeta(db, QStringLiteral("created"), s.created)
                || !putMeta(db, QStringLiteral("modified"), s.modified) || !putMeta(db, QStringLiteral("style"), encodeStyle(s.style))
                || !putMeta(db, QStringLiteral("pens"), encodePens(s.pens)) || !putMeta(db, QStringLiteral("view"), encodeView(s.view)))
                return false;
            QByteArray top;
            for (const auto& o : s.objects) top = std::max(top, o->z);
            {
                QSqlQuery q = db.prepare(writeObjectSql());
                if (db.code()) return false;
                for (const auto& o : s.objects) {
                    if (!o->z.isEmpty()) { if (!writeObject(db, q, *o)) return false; continue; }
                    Object n = *o;                 // no place in the order yet: on top
                    n.z = top = Document::zBetween(top, {});
                    if (!writeObject(db, q, n)) return false;
                }
            }
            for (const AssetHash& h : usedAssets(s.objects)) {
                const auto [data, mime] = source(h);
                if (data.isEmpty()) { if (missingAssets) ++*missingAssets; continue; }
                if (!db.exec(QStringLiteral("INSERT INTO assets (hash, mime, size, data) VALUES (?, ?, ?, ?)"),
                             {h, mime.isNull() ? QStringLiteral("") : mime, data.size(), data})) return false;
            }
            if (!thumbnail.isEmpty() && !db.exec(QStringLiteral("INSERT INTO thumb (id, png) VALUES (1, ?)"), {thumbnail})) return false;
            return db.exec(QStringLiteral("COMMIT"));
        };
        if (!db.open(temp, Db::Create) || !write()) error = db.error();
    }
    if (error.isEmpty()) error = flushFile(temp);
    if (error.isEmpty()) error = replaceFile(temp, path, replace);
    if (!error.isEmpty()) QFile::remove(temp);
    return error;
}

bool loadContent(Db& db, BoardContent& c) {
    BoardSnapshot& s = c.snapshot;
    s.boardId = QUuid::fromString(meta(db, "board_id").toString());
    if (db.code()) return false;
    s.title = cleanTitle(meta(db, "title").toString());
    s.created = meta(db, "created").toLongLong();
    s.modified = meta(db, "modified").toLongLong();
    s.style = decodeStyle(meta(db, "style").toByteArray()).value.value_or(BoardStyle{});
    s.pens = decodePens(meta(db, "pens").toByteArray()).value.value_or(QVector<PenProfile>{});
    s.view = decodeView(meta(db, "view").toByteArray());

    struct Row { QByteArray id, payload; ObjectPtr object; };
    QVector<Row> rows;
    {
        QSqlQuery q = db.prepare(QStringLiteral("SELECT id, payload FROM objects"));
        if (db.code() || !db.run(q, {})) return false;
        while (q.next()) rows.append({q.value(0).toByteArray(), q.value(1).toByteArray(), {}});
        if (q.lastError().isValid()) return false;
    }
    const auto decode = [](Row& r) {
        r.object = decodeObject(r.payload).value.value_or(nullptr);
        if (r.object && r.object->id.toRfc4122() != r.id) r.object = nullptr;
        r.payload = {};
    };
    if (rows.size() < 200) std::for_each(rows.begin(), rows.end(), decode);
    else QtConcurrent::blockingMap(rows, decode);
    s.objects.reserve(rows.size());
    for (const Row& r : rows) if (r.object) s.objects << r.object; else ++c.unreadable;

    QSqlQuery q = db.prepare(QStringLiteral("SELECT hash, mime FROM assets"));
    if (db.code() || !db.run(q, {})) return false;
    while (q.next()) c.assets.insert(q.value(0).toByteArray(), q.value(1).toString());
    return !q.lastError().isValid();
}

// ---- opening ----

bool hasLog(const QString& path) { return QFileInfo(path + QStringLiteral("-wal")).size() > 0; }

TempCopy::~TempCopy() {
    if (path.isEmpty()) return;
    for (const char* s : {"", "-wal", "-shm", "-journal"}) QFile::remove(path + QLatin1String(s));
}
bool TempCopy::make(const QString& source, const QString& folder) {
    if (!QDir().mkpath(folder)) return false;
    path = folder + u'/' + QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".tmp");
    // The log first: if the board is being written meanwhile, a log that is too old is harmless.
    return QFile::copy(source + QStringLiteral("-wal"), path + QStringLiteral("-wal")) && QFile::copy(source, path)
        && QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
}

OpenedFile openBoardFile(Db& db, TempCopy& kept, const QString& path, const QString& temp, const QString& backupFolder) {
    OpenedFile r;
    const auto fail = [&](OpenProblem p, const QString& e) { db.close(); r.problem = p; r.error = e; return r; };
    const auto failed = [&] {
        const int c = db.code() & 0xff;
        const QString e = db.error();
        if (c == Busy) return fail(OpenProblem::InUse, inUseText());
        if (c == Corrupt || c == NotADatabase) return fail(OpenProblem::Damaged, damagedText());
        return fail(OpenProblem::Failed, tr("This board could not be opened. %1").arg(e));
    };
    const auto readOnly = [&](const QString& message) {
        db.close();
        r.readOnly = true;
        r.error = message;
        if (!openForReading(db, path, temp, kept, std::numeric_limits<qint64>::max())) return failed();
        if (!passesCheck(db)) return fail(OpenProblem::Damaged, damagedText());
        if (!loadContent(db, r.content)) return failed();
        return r;
    };
    if (!QFileInfo::exists(path)) return fail(OpenProblem::Missing, tr("This board no longer exists."));

    if (hasLog(path)) {   // after a crash. Opening would already change the file, so a copy is checked first
        for (int i = 0; isInUse(path); ++i) {
            if (i == 6) return fail(OpenProblem::InUse, inUseText());
            QThread::msleep(50);
        }
        TempCopy copy;
        if (copy.make(path, temp)) {
            const bool good = db.open(copy.path, Db::ReadWrite) && db.exec(QStringLiteral("PRAGMA locking_mode=EXCLUSIVE")) && passesCheck(db);
            const int code = db.code() & 0xff;
            const bool newer = good && db.value(QStringLiteral("PRAGMA user_version")).toInt() > FormatVersion;
            db.close();
            if (newer) return readOnly(newerText());
            if (!good && code != Full && code != CantOpen && code != IoError) return fail(OpenProblem::Damaged, damagedText());
        }
    }

    if (!db.open(path, Db::ReadWrite) || !db.exec(QStringLiteral("PRAGMA locking_mode=EXCLUSIVE"))) return failed();
    const int app = db.value(QStringLiteral("PRAGMA application_id")).toInt();
    if (db.code() == 0 && app != AppFileId) return fail(OpenProblem::Damaged, damagedText());
    int version = db.value(QStringLiteral("PRAGMA user_version")).toInt();
    if (db.code()) return failed();
    if (version > FormatVersion)
        return readOnly(newerText());
    if (version < 0 || !passesCheck(db) || !hasFullLength(db, path)) {
        if (db.code()) return failed();
        return fail(OpenProblem::Damaged, damagedText());
    }
    // SQLite opens protected files without complaint and fails only when writing.
    const bool writable = bool(Handle(openHandle(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE)));
    if (!writable) return readOnly(protectedText());

    if (version < FormatVersion) {
        const QString copy = backupFolder + QStringLiteral("/%1-v%2." WB_FILE_EXTENSION).arg(QDate::currentDate().toString(Qt::ISODate)).arg(version);
        if (!QFileInfo::exists(copy)) {
            const QString part = copy + QStringLiteral(".part");
            QFile::remove(part);
            if (!QDir().mkpath(backupFolder) || !db.exec(QStringLiteral("VACUUM INTO ?"), {part})
                || !flushFile(part).isEmpty() || !replaceFile(part, copy, false).isEmpty()) {
                QFile::remove(part);
                return fail(OpenProblem::Failed, tr("This board is from an older version. It was not upgraded, because no backup could be made."));
            }
        }
        if (!db.exec(QStringLiteral("BEGIN IMMEDIATE"))) return failed();
        for (; version < FormatVersion; ++version) if (!Upgrades[version](db)) return failed();   // closing rolls back
        if (!db.exec(QStringLiteral("PRAGMA user_version=%1").arg(FormatVersion)) || !db.exec(QStringLiteral("COMMIT"))) return failed();
    }

    // Some network drives do not support the log; SQLite then keeps its older, slower journal.
    db.value(QStringLiteral("PRAGMA journal_mode=WAL"));
    const int c = db.code() & 0xff;
    if (c == CantOpen || c == ReadOnlyFile) return readOnly(protectedText());   // no log can be created in this folder
    if (c) return failed();
    if (!db.exec(QStringLiteral("PRAGMA synchronous=FULL")) || !db.exec(QStringLiteral("BEGIN IMMEDIATE"))
        || !db.exec(QStringLiteral("COMMIT")) || !loadContent(db, r.content)) return failed();
    if (r.content.unreadable)
        r.error = tr("%1 damaged objects on this board could not be read. The rest is complete.").arg(r.content.unreadable);
    return r;
}

void closeBoardFile(Db& db) {
    if (!db.isOpen()) return;
    db.value(QStringLiteral("PRAGMA wal_checkpoint(TRUNCATE)"));
    db.value(QStringLiteral("PRAGMA journal_mode=DELETE"));
    db.close();
}

FileInfo inspectFile(const QString& path, const QString& temp) {
    FileInfo i;
    const QFileInfo f(path);
    i.readOnly = !f.isWritable();
    i.modified = f.lastModified().toMSecsSinceEpoch();
    i.title = f.completeBaseName();
    TempCopy copy;
    Db db;
    if (!openForReading(db, path, temp, copy, 256 << 20)) return i;
    if (db.value(QStringLiteral("PRAGMA application_id")).toInt() != AppFileId) return i;
    const int version = db.value(QStringLiteral("PRAGMA user_version")).toInt();
    const QString id = meta(db, "board_id").toString();
    if (db.code()) return i;
    i.readable = true;
    i.readOnly |= version > FormatVersion;
    i.id = QUuid::fromString(id);
    const QString title = cleanTitle(meta(db, "title").toString());
    if (!title.isEmpty()) i.title = title;
    if (const qint64 m = meta(db, "modified").toLongLong(); m > 0) i.modified = m;
    i.thumbnail = db.value(QStringLiteral("SELECT png FROM thumb WHERE id = 1 AND length(png) < 20000000")).toByteArray();
    return i;
}

bool isIntact(const QString& path) {
    Db db;
    return !hasLog(path) && db.open(path, Db::Immutable) && passesCheck(db) && hasFullLength(db, path) && !meta(db, "board_id").isNull();
}

QString changeMeta(const QString& path, const QVariantMap& values) {
    Db db;
    if (!db.open(path, Db::ReadWrite) || !db.exec(QStringLiteral("PRAGMA locking_mode=EXCLUSIVE"))
        || !db.exec(QStringLiteral("PRAGMA synchronous=FULL"))) return db.error();
    const int app = db.value(QStringLiteral("PRAGMA application_id")).toInt(), version = db.value(QStringLiteral("PRAGMA user_version")).toInt();
    if (db.code()) return db.error();
    if (app != AppFileId || version > FormatVersion) return tr("The file cannot be changed by this version of the app.");
    if (!db.exec(QStringLiteral("BEGIN IMMEDIATE"))) return db.error();
    for (auto it = values.begin(); it != values.end(); ++it) if (!putMeta(db, it.key(), it.value())) return db.error();
    if (!db.exec(QStringLiteral("COMMIT"))) return db.error();
    closeBoardFile(db);
    return {};
}

// ---- files ----

bool isInUse(const QString& path) {
    Handle h(openHandle(path, GENERIC_READ, 0));
    return !h && GetLastError() == ERROR_SHARING_VIOLATION;
}
QString flushFile(const QString& path) {
    Handle h(openHandle(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE));
    return h && FlushFileBuffers(h.h) ? QString() : lastError();
}
QString replaceFile(const QString& from, const QString& to, bool overwrite) {
    QString a = from, b = to;
    const wchar_t* wa = native(a);
    const wchar_t* wb = native(b);
    for (int i = 0;; ++i) {   // virus scanners hold new files open for a moment
        if (MoveFileExW(wa, wb, MOVEFILE_WRITE_THROUGH | (overwrite ? MOVEFILE_REPLACE_EXISTING : 0))) return {};
        const DWORD e = GetLastError();
        if (i == 10 || (e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED)) return qt_error_string(int(e));
        Sleep(30);
    }
}
QString exchangeFile(const QString& replacement, const QString& path, const QString& keepOldAs) {
    QString a = path, b = replacement, c = keepOldAs;
    const wchar_t* wa = native(a);
    const wchar_t* wb = native(b);
    const wchar_t* wc = native(c);
    return ReplaceFileW(wa, wb, wc, REPLACEFILE_IGNORE_MERGE_ERRORS | REPLACEFILE_IGNORE_ACL_ERRORS, nullptr, nullptr) ? QString() : lastError();
}
QString copyVerified(const QString& from, const QString& to) {
    Handle in(openHandle(from, GENERIC_READ, FILE_SHARE_READ));
    return in ? copyFrom(in.h, to) : lastError();
}
bool sameBytes(const QString& a, const QString& b) {
    if (QFileInfo(a).size() != QFileInfo(b).size()) return false;
    Handle x(openHandle(a, GENERIC_READ, FILE_SHARE_READ)), y(openHandle(b, GENERIC_READ, FILE_SHARE_READ));
    QString error;
    if (!x || !y) return false;
    const QByteArray hx = hashOf(x.h, INVALID_HANDLE_VALUE, error), hy = hashOf(y.h, INVALID_HANDLE_VALUE, error);
    return error.isEmpty() && hx == hy;
}

MoveResult moveBoardFile(const QString& from, const QString& to) {
    // Held open during the whole move, so nobody can write to the source in between.
    Handle source(openHandle(from, GENERIC_READ | DELETE, FILE_SHARE_READ));
    if (!source) return {false, GetLastError() == ERROR_SHARING_VIOLATION, lastError()};
    const QString fromLog = from + QStringLiteral("-wal"), toLog = to + QStringLiteral("-wal"), part = to + QStringLiteral("-moving");
    const bool log = hasLog(from);
    if (log) if (const QString e = copyVerified(fromLog, toLog); !e.isEmpty()) return {false, false, e};
    QString error = copyFrom(source.h, part);
    if (error.isEmpty()) error = replaceFile(part, to, false);
    if (error.isEmpty() && !removeOpenFile(source.h, from)) { error = lastError(); QFile::remove(to); }
    if (!error.isEmpty()) {
        QFile::remove(part);
        if (log) QFile::remove(toLog);
        return {false, false, error};
    }
    source.close();
    if (QFile::exists(fromLog)) QFile::remove(fromLog);
    return {true, false, {}};
}

}  // namespace wb
