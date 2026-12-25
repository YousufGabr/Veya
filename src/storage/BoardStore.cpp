#include "BoardStore.h"
#include "Branding.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDate>
#include <QDir>
#include <QElapsedTimer>

namespace wb {
using namespace std::chrono_literals;

constexpr auto Grouping = 50ms, ViewInterval = 2000ms;
constexpr int MaxDelay = 30, Backups = 3;
constexpr qsizetype MaxAsset = 900'000'000;   // SQLite stores at most 1,000,000,000 bytes in one place

void Batch::add(Batch n) {
    if (objects.isEmpty()) objects = std::move(n.objects);
    else for (auto it = n.objects.cbegin(); it != n.objects.cend(); ++it) objects.insert(it.key(), it.value());
    if (n.style) style = n.style;
    if (n.title) title = n.title;
    if (n.pens) pens = n.pens;
    if (n.view) view = n.view;
    if (n.thumbnail) thumbnail = n.thumbnail;
    assets.insert(n.assets);
    modified = std::max(modified, n.modified);
}

BoardStore::BoardStore(Config c) : m_config(std::move(c)) {}

OpenedFile BoardStore::open() {
    OpenedFile r;
    std::unique_lock lock(m_mutex);
    m_thread = std::thread([this, &r] { run(&r); });
    m_done.wait(lock, [&] { return m_opened; });
    return r;
}

BoardStore::~BoardStore() {
    { const std::lock_guard lock(m_mutex); m_closing = true; }
    m_wake.notify_all();
    if (m_thread.joinable()) m_thread.join();
}

// ---- writer thread ----

void BoardStore::run(OpenedFile* result) {
    OpenedFile opened = openBoardFile(m_db, m_copy, m_config.path, m_config.tempFolder, m_config.backupFolder);
    const bool good = opened.problem == OpenProblem::None, readOnly = opened.readOnly;
    const bool worthBackup = good && !readOnly && !opened.content.snapshot.objects.isEmpty();
    {
        const std::lock_guard lock(m_mutex);
        m_known = opened.content.assets;
        m_boardId = opened.content.snapshot.boardId;
        m_readOnly = readOnly;
        m_unreadable = opened.content.unreadable > 0;
        m_running = good;
        *result = std::move(opened);
        m_opened = true;
    }
    m_done.notify_all();
    if (!good) return;
    if (worthBackup) backUp();   // before the first change is written

    std::unique_lock lock(m_mutex);
    for (;;) {
        if (!m_calls.isEmpty()) {
            const auto calls = std::exchange(m_calls, {});
            lock.unlock();
            for (const auto& f : calls) f();
            lock.lock();
            continue;
        }
        if (m_closing) break;
        if (m_pending.isEmpty()) { m_urgent = false; m_wake.wait(lock); continue; }

        const auto now = Clock::now();
        const auto due = m_urgent ? now : m_failing ? m_retryAt
                       : m_pending.onlyView() ? std::max(m_firstChange, m_viewWritten + ViewInterval) : m_firstChange + Grouping;
        if (now < due) { m_wake.wait_until(lock, due); continue; }

        Batch batch = std::exchange(m_pending, {});
        if (batch.view && !m_urgent && !batch.onlyView() && now < m_viewWritten + ViewInterval) {
            m_pending.view = std::exchange(batch.view, {});
            m_firstChange = now;
        }
        m_urgent = false;
        m_writing = true;
        m_writingContent = !batch.onlyView();
        lock.unlock();
        const bool ok = writeBatch(batch);
        const QString error = m_db.error();
        lock.lock();
        m_writing = m_writingContent = false;
        if (ok) {
            for (auto it = batch.assets.cbegin(); it != batch.assets.cend(); ++it) m_unwritten.remove(it.key());
            if (batch.view) m_viewWritten = Clock::now();
            m_failing = false; m_delay = 1; m_error.clear();
        } else {
            batch.add(std::exchange(m_pending, {}));   // what arrived meanwhile is newer
            m_pending = std::move(batch);
            m_failing = true; m_error = error;
            m_retryAt = Clock::now() + std::chrono::seconds(m_delay);
            m_delay = std::min(m_delay * 2, MaxDelay);
            ++m_failures;
        }
        lock.unlock();
        m_done.notify_all();
        if (m_config.stateChanged) m_config.stateChanged();
        lock.lock();
    }
    m_running = false;
    const auto calls = std::exchange(m_calls, {});
    lock.unlock();
    for (const auto& f : calls) f();
    if (!m_readOnly) finish(); else m_db.close();
}

bool BoardStore::writeBatch(const Batch& b) {
    if (!m_db.isOpen()) {   // the connection was lost. Never creates a file, and never writes to a different board
        const auto same = [&] {
            if (!m_db.open(m_config.path, Db::ReadWrite) || !m_db.exec(QStringLiteral("PRAGMA locking_mode=EXCLUSIVE"))) return false;
            const QUuid id = QUuid::fromString(m_db.value(QStringLiteral("SELECT value FROM meta WHERE key = 'board_id'")).toString());
            if (!m_db.code() && id != m_boardId) m_db.setError(CantOpen);
            return !m_db.code() && !m_db.value(QStringLiteral("PRAGMA journal_mode=WAL")).isNull() && m_db.exec(QStringLiteral("PRAGMA synchronous=FULL"));
        };
        if (!same()) { m_db.close(); return false; }
    }
    const auto meta = [&](const char* key, const QVariant& v) {
        return m_db.exec(QStringLiteral("INSERT OR REPLACE INTO meta (key, value) VALUES (?, ?)"), {QString::fromLatin1(key), v});
    };
    const auto all = [&] {
        if (!m_db.exec(QStringLiteral("BEGIN IMMEDIATE"))) return false;
        for (auto it = b.assets.cbegin(); it != b.assets.cend(); ++it)
            if (!m_db.exec(QStringLiteral("INSERT OR IGNORE INTO assets (hash, mime, size, data) VALUES (?, ?, ?, ?)"),
                           {it.key(), it->second.isNull() ? QStringLiteral("") : it->second, it->first.size(), blob(it->first)})) return false;
        if (!b.objects.isEmpty()) {
            QSqlQuery put = m_db.prepare(writeObjectSql());
            if (m_db.code()) return false;
            QSqlQuery remove = m_db.prepare(QStringLiteral("DELETE FROM objects WHERE id = ?"));
            if (m_db.code()) return false;
            for (auto it = b.objects.cbegin(); it != b.objects.cend(); ++it)
                if (!(it.value() ? writeObject(m_db, put, *it.value()) : m_db.run(remove, {it.key().toRfc4122()}))) return false;
        }
        return (!b.style || meta("style", encodeStyle(*b.style))) && (!b.title || meta("title", *b.title))
            && (!b.pens || meta("pens", encodePens(*b.pens))) && (!b.view || meta("view", encodeView(*b.view)))
            && (!b.modified || meta("modified", b.modified))
            && (!b.thumbnail || m_db.exec(QStringLiteral("INSERT OR REPLACE INTO thumb (id, png) VALUES (1, ?)"), {blob(*b.thumbnail)}))
            && m_db.exec(QStringLiteral("COMMIT"));
    };
    if (all()) return true;
    const int code = m_db.code() & 0xff;
    const QString text = m_db.error();
    if (code == Full) m_db.exec(QStringLiteral("ROLLBACK"));   // the connection is fine; keep the lock
    else m_db.close();
    m_db.setError(code, text);
    return false;
}

void BoardStore::backUp() {
    const QDir dir(m_config.backupFolder);
    const QString name = QDate::currentDate().toString(Qt::ISODate) + QStringLiteral("." WB_FILE_EXTENSION);
    if (dir.exists(name)) return;
    const QString target = dir.filePath(name), part = target + QStringLiteral(".part");
    QFile::remove(part);
    QString error;
    if (!dir.mkpath(QStringLiteral("."))) error = QStringLiteral("no folder");
    else if (!m_db.exec(QStringLiteral("VACUUM INTO ?"), {part})) error = m_db.error();
    else if (error = flushFile(part); error.isEmpty()) error = replaceFile(part, target, false);
    if (!error.isEmpty()) {   // not a reason to keep anyone from working
        qWarning("No backup: %s", qPrintable(error));
        QFile::remove(part);
        return;
    }
    const auto old = dir.entryList({QStringLiteral("*." WB_FILE_EXTENSION)}, QDir::Files, QDir::Name | QDir::Reversed);
    for (qsizetype i = Backups; i < old.size(); ++i) QFile::remove(dir.filePath(old[i]));
}

void BoardStore::finish() {
    if (!m_db.isOpen()) return;
    // Objects that cannot be read may still need their pictures.
    if (m_used && !m_unreadable && m_pending.isEmpty()) {
        QVector<AssetHash> unused;
        for (auto it = m_known.cbegin(); it != m_known.cend(); ++it) if (!m_used->contains(it.key())) unused << it.key();
        if (!unused.isEmpty() && m_db.exec(QStringLiteral("BEGIN IMMEDIATE"))) {
            bool ok = true;
            for (const auto& h : unused) ok = ok && m_db.exec(QStringLiteral("DELETE FROM assets WHERE hash = ?"), {h});
            m_db.exec(ok ? QStringLiteral("COMMIT") : QStringLiteral("ROLLBACK"));
        }
    }
    if (m_db.value(QStringLiteral("PRAGMA freelist_count")).toInt() > 256) {
        // Qt runs a single step of this statement, which gives back one page. Closing must not take long.
        QElapsedTimer t; t.start();
        if (m_db.exec(QStringLiteral("BEGIN IMMEDIATE"))) {
            {
                QSqlQuery q = m_db.prepare(QStringLiteral("PRAGMA incremental_vacuum"));
                for (int n = m_db.value(QStringLiteral("PRAGMA freelist_count")).toInt(); n > 0 && t.elapsed() < 1500; --n)
                    if (!m_db.run(q, {})) break;
            }
            m_db.exec(QStringLiteral("COMMIT"));
        }
    }
    closeBoardFile(m_db);
}

// ---- any thread ----

void BoardStore::write(Batch b) {
    {
        const std::lock_guard lock(m_mutex);
        if (m_readOnly) {
            if (b.onlyView() || (b.objects.isEmpty() && !b.style)) return;
            m_failing = true;
            m_error = QCoreApplication::translate("Storage", "This board is read-only. Changes are not saved. Save a copy to keep them.");
        } else {
            // Something waiting for the view's turn does not count as the start of a group.
            if (m_pending.isEmpty() || (m_pending.onlyView() && !b.onlyView())) m_firstChange = Clock::now();
            m_pending.add(std::move(b));
        }
    }
    m_wake.notify_all();
}

bool BoardStore::flush(int timeoutMs) {
    std::unique_lock lock(m_mutex);
    if (m_readOnly) return !m_failing;
    if (idle()) return true;
    if (!m_running) return false;
    m_urgent = true;
    m_wake.notify_all();
    const int before = m_failures;
    const auto ready = [&] { return idle() || m_failures != before; };
    if (timeoutMs < 0) m_done.wait(lock, ready);
    else m_done.wait_for(lock, std::chrono::milliseconds(timeoutMs), ready);
    return idle();
}

bool BoardStore::call(std::function<void()> f) const {
    bool done = false;
    {
        std::unique_lock lock(m_mutex);
        if (!m_running) return false;
        m_calls << [&] {
            f();
            const std::lock_guard l(m_mutex);
            done = true;
            m_done.notify_all();
        };
        m_wake.notify_all();
        m_done.wait(lock, [&] { return done; });
    }
    return true;
}

bool BoardStore::copyTo(const QString& path) {
    bool ok = false;
    call([&] {
        { const std::lock_guard l(m_mutex); if (!idle() || m_readOnly) return; }
        const QString part = path + QStringLiteral("-new");
        QFile::remove(part);
        ok = m_db.isOpen() && m_db.exec(QStringLiteral("VACUUM INTO ?"), {part}) && flushFile(part).isEmpty()
            && replaceFile(part, path, true).isEmpty();
        if (!ok) QFile::remove(part);
    });
    return ok;
}

void BoardStore::removeUnusedAssets(QSet<AssetHash> used) { const std::lock_guard l(m_mutex); m_used = std::move(used); }
QString BoardStore::error() const { const std::lock_guard l(m_mutex); return m_error; }
SaveState BoardStore::state() const {
    const std::lock_guard l(m_mutex);
    return m_failing ? SaveState::Failing : m_writingContent || !m_pending.onlyView() ? SaveState::Saving : SaveState::Saved;
}

AssetHash BoardStore::put(const QByteArray& data, const QString& mime) {
    if (data.size() > MaxAsset) { qWarning("Content too large"); return {}; }
    const AssetHash h = QCryptographicHash::hash(data, QCryptographicHash::Sha256);
    {
        const std::lock_guard lock(m_mutex);
        if (m_known.contains(h)) return h;
        m_known.insert(h, mime);
        m_unwritten.insert(h, data);
    }
    if (Batch b; true) {
        b.assets.insert(h, {data, mime});
        write(std::move(b));
    }
    if (m_config.stateChanged) m_config.stateChanged();
    return h;
}

QByteArray BoardStore::get(const AssetHash& h) const {
    {
        const std::lock_guard lock(m_mutex);
        if (!m_known.contains(h)) return {};
        if (const auto it = m_unwritten.constFind(h); it != m_unwritten.cend()) return *it;
        if (const QByteArray* c = m_cache.object(h)) return *c;
    }
    QByteArray data;
    call([&] {
        // m_db belongs to this thread; reading does not change the store.
        Db& db = const_cast<Db&>(m_db);
        if (db.isOpen()) data = db.value(QStringLiteral("SELECT data FROM assets WHERE hash = ?"), {h}).toByteArray();
    });
    if (!data.isEmpty() && QCryptographicHash::hash(data, QCryptographicHash::Sha256) != h) data.clear();   // damaged
    if (!data.isEmpty()) {
        const std::lock_guard lock(m_mutex);
        m_cache.insert(h, new QByteArray(data), data.size());
    }
    return data;
}
QString BoardStore::mime(const AssetHash& h) const { const std::lock_guard l(m_mutex); return m_known.value(h); }

void BoardStore::testLimitSize(bool on) {
    call([&] { m_db.exec(QStringLiteral("PRAGMA max_page_count=%1").arg(on ? 1 : 1'000'000'000)); });
}
void BoardStore::testDisconnect() { call([&] { m_db.close(); }); }

}  // namespace wb
