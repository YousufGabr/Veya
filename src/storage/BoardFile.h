// The .wboard file: an SQLite database. Everything that knows its tables is here.
#pragma once
#include "Storage.h"
#include <QSqlDatabase>
#include <QSqlQuery>
#include <functional>

namespace wb {

inline constexpr int FormatVersion = 1;
inline constexpr int AppFileId = 0x57424F44;   // "WBOD"

// One database connection, used by one thread. Errors are kept in code() (SQLite's number) and error().
class Db {
public:
    enum Mode { ReadWrite, Create, ReadOnly, Immutable };   // Immutable: no locks, log ignored
    Db() = default;
    Db(const Db&) = delete;
    ~Db() { close(); }
    bool open(const QString& path, Mode);
    void close();
    bool isOpen() const { return !m_name.isEmpty(); }
    bool exec(const QString& sql, const QVariantList& values = {});
    QVariant value(const QString& sql, const QVariantList& values = {});   // first column of the first row
    QSqlQuery prepare(const QString& sql);
    bool run(QSqlQuery&, const QVariantList& values);
    int code() const { return m_code; }                      // 0 = fine
    QString error() const { return m_error; }                // for people
    void setError(int code, const QString& detail = {});
private:
    void keep(const QSqlError&);
    QString m_name, m_error;
    int m_code = 0;
};
enum SqliteCode { Busy = 5, ReadOnlyFile = 8, IoError = 10, Corrupt = 11, Full = 13, CantOpen = 14, NotADatabase = 26 };

struct BoardContent {
    BoardSnapshot snapshot;               // objects in no particular order
    QHash<AssetHash, QString> assets;     // hash -> mime
    int unreadable = 0;                   // objects that could not be decoded; they stay in the file
};
struct OpenedFile {
    OpenProblem problem = OpenProblem::None;
    QString error;                        // also set without a problem, as a message
    bool readOnly = false;
    BoardContent content;
};
struct FileInfo {                         // what the list of boards needs
    bool readable = false, readOnly = false;
    QUuid id;
    QString title;
    qint64 modified = 0;
    QByteArray thumbnail;                 // PNG
};

QVariant blob(const QByteArray&);         // an empty array stays a blob and does not become NULL
QByteArray encodeView(const Viewport&);
Viewport decodeView(const QByteArray&);
QByteArray encodeThumbnail(const QImage&);   // as PNG, at most 800 pixels wide and high

// Adds or replaces an object.
bool writeObject(Db&, QSqlQuery& prepared, const Object&);
QString writeObjectSql();

using AssetSource = std::function<std::pair<QByteArray, QString>(const AssetHash&)>;
QSet<AssetHash> usedAssets(const QVector<ObjectPtr>&);
// Writes a complete new file: under a temporary name first, then renamed. Empty result = success.
QString writeBoardFile(const QString& path, const BoardSnapshot&, const AssetSource&, const QByteArray& thumbnail,
                       bool replace, int* missingAssets = nullptr);

struct TempCopy {                         // the file and its log, copied; removed at the end
    QString path;
    TempCopy() = default;
    TempCopy(const TempCopy&) = delete;
    ~TempCopy();
    bool make(const QString& source, const QString& tempFolder);
};
bool hasLog(const QString& path);         // left by a crash, or in use

// Opens for editing: checks, upgrades, takes the exclusive lock and loads. Damaged files are not changed.
// Files that cannot be written and files from newer versions are opened for reading, from "copy" if they have a log.
OpenedFile openBoardFile(Db&, TempCopy& copy, const QString& path, const QString& tempFolder, const QString& backupFolder);
bool loadContent(Db&, BoardContent&);
void closeBoardFile(Db&);                 // folds the log into the file

FileInfo inspectFile(const QString& path, const QString& tempFolder);   // never changes the file
bool isIntact(const QString& path);       // a complete board that passes the check
QString changeMeta(const QString& path, const QVariantMap&);            // for a board that is not open; empty = success


// Windows file functions
bool isInUse(const QString& path);
QString flushFile(const QString& path);
QString replaceFile(const QString& from, const QString& to, bool overwrite);   // within one drive, atomic
QString exchangeFile(const QString& replacement, const QString& path, const QString& keepOldAs);
// Copies, compares, and only then removes the source, with a log if there is one. The target must not exist.
struct MoveResult { bool ok = false, inUse = false; QString error; };
MoveResult moveBoardFile(const QString& from, const QString& to);
bool sameBytes(const QString& a, const QString& b);
QString copyVerified(const QString& from, const QString& to);

}  // namespace wb
