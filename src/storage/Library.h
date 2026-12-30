// The list of boards in the chosen folder. Main thread, except for reading and moving files.
#pragma once
#include "BoardSession.h"
#include "Settings.h"
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <map>

namespace wb {

class Library final : public IBoardLibrary {
    Q_OBJECT
public:
    Library(const Paths&, Settings&);      // reads nothing until it is needed
    ~Library() override;

    QString folder() const override;
    QVector<BoardInfo> boards() const override;
    Result<QUuid> create(const QString& title, const BoardStyle&, const QVector<PenProfile>& pens) override;
    Result<QUuid> add(const BoardSnapshot&, const AssetMap&, const QByteArray& thumbnail = {}) override;
    Result<QUuid> replace(QUuid existingId, const BoardSnapshot&, const AssetMap&, const QByteArray& thumbnail = {}) override;
    OpenResult open(QUuid) override;
    Result<QUuid> openFile(const QString& path) override;
    bool rename(QUuid, const QString&) override;
    void remove(QUuid) override;
    void undoRemove(QUuid) override;
    void setFolder(const QString&, bool moveBoards) override;
    std::optional<qint64> newestBackup(QUuid) const override;
    Result<QUuid> restoreBackup(QUuid) override;
    void shutdown() override;

    void rescan();                          // looks at the folder now
    bool moving() const { return m_move.has_value(); }
    int removeDelayMs = 8000;               // for tests
    std::function<bool(const QString&)> trash;

private:
    struct Stamp {                          // tells whether a file has changed
        qint64 size = -1, time = 0, logSize = 0, logTime = 0;
        bool writable = true;
        bool operator==(const Stamp&) const = default;
        static Stamp of(const QString& path);
    };
    struct Entry { BoardInfo info; Stamp stamp; };
    struct Known { QUuid id; QString title; qint64 modified = 0; };   // from the index, for files that cannot be read
    struct Move { QUuid id; QString from, to; QFuture<MoveResult> result; };

    void ensureScanned() const;
    bool scan();                            // true if the list is different now
    void refresh(QUuid, const QString& path);   // one file, after it was written here
    void scanSoon() { if (!m_shutdown) m_scanTimer.start(); }
    void watch();
    bool makeFolder(QString& error);
    std::shared_ptr<BoardSession> session(QUuid) const;
    bool rescue(BoardSession&);
    void closed(const BoardSession&);
    void renameFile(QUuid, const QString& title);
    QString newestIntactBackup(QUuid) const;
    QString backupFolder(QUuid id) const;
    void tryRemove(QUuid);
    bool finishRemove(QUuid);
    void moveNext();
    void finishMove(bool andContinue = true);
    void finishMoveOf(QUuid);
    void loadIndex();
    void saveIndex();
    bool saveMoves();
    bool isSource(const QString& path) const;

    Paths m_paths;
    Settings& m_settings;
    std::map<QUuid, Entry> m_entries;
    QHash<QUuid, std::weak_ptr<BoardSession>> m_open;
    QHash<QUuid, std::shared_ptr<QTimer>> m_removed;
    QHash<QString, Known> m_index;          // lower-case path
    QByteArray m_savedIndex;
    QStringList m_sources;                  // folders whose boards still have to come to folder()
    QSet<QString> m_notMoved;               // failed, tried again at the next start
    std::optional<Move> m_move;
    QFutureWatcher<MoveResult> m_moveWatcher;
    int m_moveDone = 0, m_moveTotal = 0;
    QFileSystemWatcher m_watcher;
    QTimer m_scanTimer, m_lostTimer;
    bool m_scanned = false, m_scanning = false, m_shutdown = false;
};

}  // namespace wb
