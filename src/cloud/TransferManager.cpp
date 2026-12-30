#include "TransferManager.h"
#include "CredentialStore.h"
#include "ShareCodec.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>

namespace wb {
namespace {

QString sanitizeKeySegment(const QString& raw) {
    QString out;
    out.reserve(raw.size());
    for (QChar c : raw) {
        if (c.isLetterOrNumber() || c == u'_' || c == u'-') {
            out.append(c);
        } else {
            out.append(u'_');
        }
    }
    return out.isEmpty() ? QStringLiteral("board") : out;
}

void touchMtime(const QString& path) {
    QFile f(path);
    if (f.exists()) {
        f.setFileTime(QDateTime::currentDateTimeUtc(), QFileDevice::FileModificationTime);
    }
}

}  // namespace

struct TransferManager::UploadBatch {
    QVector<UploadItem> items;
    std::function<void(double)> progress;
    std::function<void(CloudError)> done;
    QVector<qint64> itemSent;
    qint64 totalBytes = 0;
    int nextIndex = 0;
    int inFlight = 0;
    int finishedCount = 0;
    bool completed = false;
    QVector<QNetworkReply*> activeReplies;
};

struct TransferManager::DownloadBatch {
    struct Task {
        bool isManifest = false;
        int assetIndex = -1;
        QUrl url;
        qint64 expectedBytes = 0;
    };

    QString boardId;
    int version = 1;
    QVector<DownloadAssetSpec> assetSpecs;
    std::function<void(double)> progress;
    std::function<void(BoardSnapshot, AssetMap, CloudError)> done;

    QByteArray manifestBytes;
    bool manifestFromCache = false;
    QHash<AssetHash, QByteArray> downloadedAssets;
    QHash<AssetHash, bool> assetFromCache;

    QVector<Task> tasks;
    QVector<qint64> taskReceived;
    qint64 cachedCompletedBytes = 0;
    qint64 totalEstimatedBytes = 0;
    int nextIndex = 0;
    int inFlight = 0;
    int finishedCount = 0;
    bool completed = false;
    QVector<QNetworkReply*> activeReplies;
};

QString TransferManager::defaultCacheDir() {
    if (CredentialStore::detectPortableMode()) {
        return QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/Data/Cache/cloud"));
    }
    return QDir::cleanPath(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/cloud"));
}

TransferManager::TransferManager(QNetworkAccessManager* nam, QString cacheDir,
                                 qint64 maxCacheBytes, QObject* parent)
    : QObject(parent)
    , m_nam(nam)
    , m_cacheDir(cacheDir.isEmpty() ? defaultCacheDir() : std::move(cacheDir))
    , m_maxCacheBytes(maxCacheBytes) {}

TransferManager::~TransferManager() {
    // Abort active replies without firing external callbacks during destruction.
    for (auto& b : m_activeUploads) {
        b->completed = true;
        auto replies = std::exchange(b->activeReplies, {});
        for (QNetworkReply* r : replies) {
            if (r) {
                r->disconnect(this);
                r->abort();
                r->deleteLater();
            }
        }
    }
    m_activeUploads.clear();
    for (auto& b : m_activeDownloads) {
        b->completed = true;
        auto replies = std::exchange(b->activeReplies, {});
        for (QNetworkReply* r : replies) {
            if (r) {
                r->disconnect(this);
                r->abort();
                r->deleteLater();
            }
        }
    }
    m_activeDownloads.clear();
}

QString TransferManager::bundleCachePath(const QString& boardId, int version) const {
    return m_cacheDir + QStringLiteral("/bundles/%1_v%2.wbshare")
                            .arg(sanitizeKeySegment(boardId))
                            .arg(version);
}

QString TransferManager::assetCachePath(const AssetHash& hash) const {
    return m_cacheDir + QStringLiteral("/assets/") + QString::fromLatin1(hash.toHex());
}

std::optional<QByteArray> TransferManager::readCacheFile(const QString& path) const {
    QFile f(path);
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }
    QByteArray data = f.readAll();
    f.close();
    touchMtime(path);
    return data;
}

void TransferManager::writeCacheFile(const QString& path, const QByteArray& bytes) const {
    if (m_maxCacheBytes <= 0 || bytes.size() > m_maxCacheBytes) {
        return;
    }
    const QFileInfo fi(path);
    if (!QDir().mkpath(fi.absolutePath())) {
        return;
    }
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly)) {
        return;
    }
    if (out.write(bytes) != bytes.size()) {
        out.cancelWriting();
        return;
    }
    out.commit();
}

void TransferManager::evictCacheIfNeeded() const {
    if (m_maxCacheBytes <= 0 || !QDir(m_cacheDir).exists()) {
        return;
    }
    struct Entry {
        QString path;
        qint64 size = 0;
        qint64 mtime = 0;
    };
    QVector<Entry> entries;
    qint64 total = 0;
    QDirIterator it(m_cacheDir, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QFileInfo fi = it.fileInfo();
        const qint64 sz = fi.size();
        total += sz;
        entries.append({fi.absoluteFilePath(), sz, fi.lastModified().toMSecsSinceEpoch()});
    }
    if (total <= m_maxCacheBytes) {
        return;
    }
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        return a.mtime < b.mtime;
    });
    for (const Entry& e : entries) {
        if (total <= m_maxCacheBytes) break;
        if (QFile::remove(e.path)) {
            total -= e.size;
        }
    }
}

void TransferManager::clearCache() {
    if (!m_cacheDir.isEmpty()) {
        QDir(m_cacheDir).removeRecursively();
    }
}

CloudError TransferManager::mapTransferError(QNetworkReply* reply, int httpStatus) {
    if (reply->error() == QNetworkReply::OperationCanceledError) {
        return {CloudErrorCode::Cancelled, QStringLiteral("Transfer cancelled.")};
    }
    if (httpStatus == 0) {
        return {CloudErrorCode::Offline, QStringLiteral("Network error during file transfer.")};
    }
    if (httpStatus == 403 || httpStatus == 401) {
        return {CloudErrorCode::Forbidden, QStringLiteral("Transfer URL expired or rejected.")};
    }
    if (httpStatus == 404) {
        return {CloudErrorCode::NotFound, QStringLiteral("Remote file not found.")};
    }
    if (httpStatus == 413) {
        return {CloudErrorCode::TooLarge, QStringLiteral("Uploaded file exceeds server size limit.")};
    }
    return {CloudErrorCode::ServerError,
            QStringLiteral("File transfer failed (HTTP %1).").arg(httpStatus)};
}

void TransferManager::uploadBatch(QVector<UploadItem> items,
                                  std::function<void(double)> progress,
                                  std::function<void(CloudError)> done) {
    if (items.isEmpty()) {
        if (progress) progress(1.0);
        if (done) done({});
        return;
    }

    auto batch = std::make_shared<UploadBatch>();
    batch->items = std::move(items);
    batch->progress = std::move(progress);
    batch->done = std::move(done);
    batch->itemSent.fill(0, batch->items.size());
    for (const auto& item : batch->items) {
        batch->totalBytes += qMax<qint64>(1, item.data.size());
    }

    m_activeUploads.append(batch);
    pumpUploadBatch(batch);
}

void TransferManager::pumpUploadBatch(const std::shared_ptr<UploadBatch>& batch) {
    while (!batch->completed
           && batch->inFlight < MaxConcurrentTransfers
           && batch->nextIndex < batch->items.size()) {
        const int idx = batch->nextIndex++;
        const UploadItem& item = batch->items[idx];

        QNetworkRequest req(item.url);
        req.setHeader(QNetworkRequest::ContentTypeHeader, item.contentType);
        req.setHeader(QNetworkRequest::ContentLengthHeader, static_cast<qint64>(item.data.size()));
        req.setTransferTimeout(120'000);

        QNetworkReply* reply = m_nam->put(req, item.data);
        batch->inFlight += 1;
        batch->activeReplies.append(reply);

        connect(reply, &QNetworkReply::uploadProgress, this, [batch, idx](qint64 sent, qint64) {
            if (batch->completed) return;
            batch->itemSent[idx] = qMin<qint64>(sent, batch->items[idx].data.size());
            if (batch->progress) {
                qint64 sum = 0;
                for (qint64 v : batch->itemSent) sum += v;
                batch->progress(qBound(0.0, double(sum) / double(qMax<qint64>(1, batch->totalBytes)), 1.0));
            }
        });

        connect(reply, &QNetworkReply::finished, this, [this, batch, idx, reply]() {
            batch->activeReplies.removeOne(reply);
            batch->inFlight -= 1;

            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QNetworkReply::NetworkError netErr = reply->error();
            const CloudError err = (netErr != QNetworkReply::NoError || status < 200 || status >= 300)
                ? mapTransferError(reply, status)
                : CloudError{};
            reply->deleteLater();

            if (batch->completed) return;
            if (err) {
                failUploadBatch(batch, err);
                return;
            }

            batch->itemSent[idx] = qMax<qint64>(1, batch->items[idx].data.size());
            batch->finishedCount += 1;
            if (batch->progress) {
                qint64 sum = 0;
                for (qint64 v : batch->itemSent) sum += v;
                batch->progress(qBound(0.0, double(sum) / double(qMax<qint64>(1, batch->totalBytes)), 1.0));
            }

            if (batch->finishedCount == batch->items.size()) {
                batch->completed = true;
                m_activeUploads.removeOne(batch);
                auto cb = std::move(batch->done);
                if (cb) cb({});
                return;
            }
            pumpUploadBatch(batch);
        });
    }
}

void TransferManager::failUploadBatch(const std::shared_ptr<UploadBatch>& batch, const CloudError& err) {
    if (batch->completed) return;
    batch->completed = true;
    m_activeUploads.removeOne(batch);
    auto replies = std::exchange(batch->activeReplies, {});
    for (QNetworkReply* r : replies) {
        if (r) {
            r->disconnect(this);
            r->abort();
            r->deleteLater();
        }
    }
    auto cb = std::move(batch->done);
    if (cb) cb(err);
}

void TransferManager::downloadBoard(const QString& boardId, int version, const QUrl& manifestUrl,
                                    QVector<DownloadAssetSpec> assets,
                                    std::function<void(double)> progress,
                                    std::function<void(BoardSnapshot, AssetMap, CloudError)> done) {
    auto batch = std::make_shared<DownloadBatch>();
    batch->boardId = boardId;
    batch->version = version;
    batch->assetSpecs = std::move(assets);
    batch->progress = std::move(progress);
    batch->done = std::move(done);

    // 1. Check LRU cache for bundle manifest.
    const QString bPath = bundleCachePath(boardId, version);
    if (auto cachedBundle = readCacheFile(bPath)) {
        if (decodeShareBundle(*cachedBundle)) {
            batch->manifestBytes = std::move(*cachedBundle);
            batch->manifestFromCache = true;
            batch->cachedCompletedBytes += qMax<qint64>(1, batch->manifestBytes.size());
            batch->totalEstimatedBytes += qMax<qint64>(1, batch->manifestBytes.size());
        } else {
            QFile::remove(bPath);
        }
    }
    if (!batch->manifestFromCache) {
        DownloadBatch::Task t;
        t.isManifest = true;
        t.url = manifestUrl;
        t.expectedBytes = 4096;  // initial estimate until Content-Length arrives
        batch->tasks.append(t);
        batch->totalEstimatedBytes += t.expectedBytes;
    }

    // 2. Check LRU cache for each asset.
    for (int i = 0; i < batch->assetSpecs.size(); ++i) {
        const auto& spec = batch->assetSpecs[i];
        const QString aPath = assetCachePath(spec.hash);
        bool hit = false;
        if (auto cachedAsset = readCacheFile(aPath)) {
            if ((spec.size <= 0 || cachedAsset->size() == spec.size)
                && verifyAssetBytes(*cachedAsset, spec.hash, spec.mime)) {
                batch->downloadedAssets.insert(spec.hash, std::move(*cachedAsset));
                batch->assetFromCache.insert(spec.hash, true);
                const qint64 sz = qMax<qint64>(1, spec.size);
                batch->cachedCompletedBytes += sz;
                batch->totalEstimatedBytes += sz;
                hit = true;
            } else {
                QFile::remove(aPath);
            }
        }
        if (!hit) {
            DownloadBatch::Task t;
            t.isManifest = false;
            t.assetIndex = i;
            t.url = spec.url;
            t.expectedBytes = qMax<qint64>(1, spec.size);
            batch->tasks.append(t);
            batch->totalEstimatedBytes += t.expectedBytes;
        }
    }

    batch->taskReceived.fill(0, batch->tasks.size());

    // Fast path: full cache hit -> zero network requests!
    if (batch->tasks.isEmpty()) {
        if (batch->progress) batch->progress(1.0);
        finishDownloadBatch(batch);
        return;
    }

    m_activeDownloads.append(batch);
    pumpDownloadBatch(batch);
}

void TransferManager::pumpDownloadBatch(const std::shared_ptr<DownloadBatch>& batch) {
    while (!batch->completed
           && batch->inFlight < MaxConcurrentTransfers
           && batch->nextIndex < batch->tasks.size()) {
        const int idx = batch->nextIndex++;
        const auto& task = batch->tasks[idx];

        QNetworkRequest req(task.url);
        req.setTransferTimeout(120'000);
        QNetworkReply* reply = m_nam->get(req);
        batch->inFlight += 1;
        batch->activeReplies.append(reply);

        connect(reply, &QNetworkReply::downloadProgress, this, [batch, idx](qint64 recv, qint64 total) {
            if (batch->completed) return;
            if (total > 0 && total != batch->tasks[idx].expectedBytes) {
                batch->totalEstimatedBytes += (total - batch->tasks[idx].expectedBytes);
                batch->tasks[idx].expectedBytes = total;
            }
            batch->taskReceived[idx] = recv;
            if (batch->progress) {
                qint64 sum = batch->cachedCompletedBytes;
                for (qint64 v : batch->taskReceived) sum += v;
                batch->progress(qBound(0.0, double(sum) / double(qMax<qint64>(1, batch->totalEstimatedBytes)), 0.99));
            }
        });

        connect(reply, &QNetworkReply::finished, this, [this, batch, idx, reply]() {
            batch->activeReplies.removeOne(reply);
            batch->inFlight -= 1;

            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QNetworkReply::NetworkError netErr = reply->error();
            const QByteArray payload = reply->readAll();
            const CloudError err = (netErr != QNetworkReply::NoError || status < 200 || status >= 300)
                ? mapTransferError(reply, status)
                : CloudError{};
            reply->deleteLater();

            if (batch->completed) return;
            if (err) {
                failDownloadBatch(batch, err);
                return;
            }

            const auto& task = batch->tasks[idx];
            if (task.isManifest) {
                batch->manifestBytes = payload;
            } else {
                const auto& spec = batch->assetSpecs[task.assetIndex];
                batch->downloadedAssets.insert(spec.hash, payload);
            }

            batch->taskReceived[idx] = qMax<qint64>(payload.size(), task.expectedBytes);
            batch->finishedCount += 1;
            if (batch->progress) {
                qint64 sum = batch->cachedCompletedBytes;
                for (qint64 v : batch->taskReceived) sum += v;
                batch->progress(qBound(0.0, double(sum) / double(qMax<qint64>(1, batch->totalEstimatedBytes)), 0.99));
            }

            if (batch->finishedCount == batch->tasks.size()) {
                m_activeDownloads.removeOne(batch);
                finishDownloadBatch(batch);
                return;
            }
            pumpDownloadBatch(batch);
        });
    }
}

void TransferManager::failDownloadBatch(const std::shared_ptr<DownloadBatch>& batch, const CloudError& err) {
    if (batch->completed) return;
    batch->completed = true;
    m_activeDownloads.removeOne(batch);
    auto replies = std::exchange(batch->activeReplies, {});
    for (QNetworkReply* r : replies) {
        if (r) {
            r->disconnect(this);
            r->abort();
            r->deleteLater();
        }
    }
    auto cb = std::move(batch->done);
    if (cb) cb({}, {}, err);
}

void TransferManager::finishDownloadBatch(const std::shared_ptr<DownloadBatch>& batch) {
    if (batch->completed) return;
    batch->completed = true;

    const auto decoded = decodeShareBundle(batch->manifestBytes);
    if (!decoded) {
        auto cb = std::move(batch->done);
        if (cb) cb({}, {}, {CloudErrorCode::InvalidData, decoded.error});
        return;
    }

    AssetMap verifiedAssets;
    for (const auto& meta : decoded.value->assets) {
        const auto it = batch->downloadedAssets.constFind(meta.hash);
        if (it == batch->downloadedAssets.constEnd()) {
            auto cb = std::move(batch->done);
            if (cb) cb({}, {}, {CloudErrorCode::InvalidData, QStringLiteral("Missing referenced asset in shared board.")});
            return;
        }
        if (it->size() != meta.size || !verifyAssetBytes(*it, meta.hash, meta.mime)) {
            auto cb = std::move(batch->done);
            if (cb) cb({}, {}, {CloudErrorCode::InvalidData, QStringLiteral("Shared board asset failed integrity verification.")});
            return;
        }
        verifiedAssets.insert(meta.hash, {*it, meta.mime});
    }

    // Write newly downloaded, verified data to the LRU disk cache.
    bool wroteAny = false;
    if (!batch->manifestFromCache) {
        writeCacheFile(bundleCachePath(batch->boardId, batch->version), batch->manifestBytes);
        wroteAny = true;
    }
    for (auto it = verifiedAssets.constBegin(); it != verifiedAssets.constEnd(); ++it) {
        if (!batch->assetFromCache.value(it.key(), false)) {
            writeCacheFile(assetCachePath(it.key()), it->first);
            wroteAny = true;
        }
    }
    if (wroteAny) {
        evictCacheIfNeeded();
    }

    if (batch->progress) batch->progress(1.0);
    auto cb = std::move(batch->done);
    if (cb) cb(std::move(decoded.value->snapshot), std::move(verifiedAssets), {});
}

void TransferManager::fetchAsset(const AssetHash& hash, const QString& mime, qint64 expectedSize,
                                 const QUrl& url, std::function<void(QByteArray, CloudError)> done) {
    if (hash.size() != 32 || !isAllowedShareMime(mime) || expectedSize <= 0 || expectedSize > MaxShareAssetBytes) {
        if (done) done({}, {CloudErrorCode::InvalidData, QStringLiteral("Invalid asset metadata.")});
        return;
    }

    const QString cachePath = assetCachePath(hash);
    if (auto cached = readCacheFile(cachePath)) {
        if (cached->size() == expectedSize && verifyAssetBytes(*cached, hash, mime)) {
            if (done) done(std::move(*cached), {});
            return;
        }
        QFile::remove(cachePath);
    }

    if (!m_nam || !url.isValid()) {
        if (done) done({}, {CloudErrorCode::InvalidData, QStringLiteral("Invalid asset download URL.")});
        return;
    }

    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(30'000);         // without any progress
    QNetworkReply* reply = m_nam->get(req);
    const QPointer<TransferManager> self(this);

    connect(reply, &QNetworkReply::finished, this,
            [self, reply, hash, mime, expectedSize, cachePath, done = std::move(done)]() mutable {
                const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                const QByteArray body = reply->readAll();
                const CloudError err = (reply->error() != QNetworkReply::NoError || httpStatus < 200 || httpStatus >= 300)
                    ? mapTransferError(reply, httpStatus)
                    : CloudError{};
                reply->deleteLater();

                if (!self) return;
                if (err) {
                    if (done) done({}, err);
                    return;
                }
                if (body.size() != expectedSize || !verifyAssetBytes(body, hash, mime)) {
                    if (done) done({}, {CloudErrorCode::InvalidData, QStringLiteral("Live room asset failed verification.")});
                    return;
                }
                self->writeCacheFile(cachePath, body);
                self->evictCacheIfNeeded();
                if (done) done(body, {});
            });
}

void TransferManager::cancelAll() {
    auto uploads = std::exchange(m_activeUploads, {});
    for (auto& batch : uploads) {
        if (batch->completed) continue;
        batch->completed = true;
        auto replies = std::exchange(batch->activeReplies, {});
        for (QNetworkReply* r : replies) {
            if (r) {
                r->disconnect(this);
                r->abort();
                r->deleteLater();
            }
        }
        auto cb = std::move(batch->done);
        if (cb) cb({CloudErrorCode::Cancelled, QStringLiteral("Transfer cancelled.")});
    }

    auto downloads = std::exchange(m_activeDownloads, {});
    for (auto& batch : downloads) {
        if (batch->completed) continue;
        batch->completed = true;
        auto replies = std::exchange(batch->activeReplies, {});
        for (QNetworkReply* r : replies) {
            if (r) {
                r->disconnect(this);
                r->abort();
                r->deleteLater();
            }
        }
        auto cb = std::move(batch->done);
        if (cb) cb({}, {}, {CloudErrorCode::Cancelled, QStringLiteral("Transfer cancelled.")});
    }
}

}  // namespace wb
