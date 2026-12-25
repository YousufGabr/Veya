// Writes one board. Its thread owns the only connection to the file.
#pragma once
#include "BoardFile.h"
#include <QCache>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace wb {

// Changes waiting to be written: only the last version of everything.
struct Batch {
    QHash<ObjectId, ObjectPtr> objects;   // null = deleted
    std::optional<BoardStyle> style;
    std::optional<QString> title;
    std::optional<QVector<PenProfile>> pens;
    std::optional<Viewport> view;
    std::optional<QByteArray> thumbnail;
    QHash<AssetHash, QPair<QByteArray, QString>> assets;
    qint64 modified = 0;

    void add(Batch newer);
    bool onlyView() const { return objects.isEmpty() && !style && !title && !pens && !thumbnail && assets.isEmpty() && !modified; }
    bool isEmpty() const { return onlyView() && !view; }
};

class BoardStore final : public IAssetStore {
public:
    struct Config {
        QString path, tempFolder, backupFolder;
        std::function<void()> stateChanged;   // called in the writer thread
    };
    explicit BoardStore(Config);
    ~BoardStore() override;                    // closes; what is not written by then is lost, so flush first
    OpenedFile open();                         // once; waits until the board is loaded

    void write(Batch);
    // Everything on disk? Tries at once, even while waiting for the next attempt, and gives up when that fails.
    // timeoutMs < 0: as long as it takes.
    bool flush(int timeoutMs);
    void removeUnusedAssets(QSet<AssetHash> used);   // done when closing
    bool copyTo(const QString& path);                // exact copy; only if everything is written
    SaveState state() const;
    QString error() const;

    AssetHash put(const QByteArray&, const QString& mime) override;
    QByteArray get(const AssetHash&) const override;
    QString mime(const AssetHash&) const override;

    // Runs in the writer thread, for tests: a file that cannot grow, a drive that disappears.
    void testLimitSize(bool);
    void testDisconnect();

private:
    using Clock = std::chrono::steady_clock;
    void run(OpenedFile* result);
    bool writeBatch(const Batch&);
    void backUp();
    void finish();
    bool call(std::function<void()>) const;           // in the writer thread, waits
    bool idle() const { return m_pending.isEmpty() && !m_writing; }

    Config m_config;
    std::thread m_thread;
    Db m_db;                                          // writer thread
    TempCopy m_copy;
    QUuid m_boardId;
    mutable std::mutex m_mutex;                       // for everything below
    mutable std::condition_variable m_wake, m_done;
    mutable QVector<std::function<void()>> m_calls;   // reads, before writes
    Batch m_pending;
    QHash<AssetHash, QByteArray> m_unwritten;         // stay in memory until they are on disk
    QHash<AssetHash, QString> m_known;
    mutable QCache<AssetHash, QByteArray> m_cache{64 << 20};
    std::optional<QSet<AssetHash>> m_used;
    Clock::time_point m_firstChange, m_retryAt, m_viewWritten;
    int m_delay = 1, m_failures = 0;
    bool m_opened = false, m_running = false, m_closing = false, m_writing = false, m_writingContent = false,
         m_urgent = false, m_failing = false, m_readOnly = false, m_unreadable = false;
    QString m_error;
};

}  // namespace wb
