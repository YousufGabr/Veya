// Parallel presigned S3 PUT/GET transfer engine with progress aggregation, cancellation, integrity verification, and 200 MiB LRU disk cache.
#pragma once
#include "Cloud.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QUrl>
#include <QVector>
#include <functional>
#include <memory>

namespace wb {

class TransferManager : public QObject {
    Q_OBJECT
public:
    static constexpr int MaxConcurrentTransfers = 4;
    static constexpr qint64 DefaultMaxCacheBytes = 200LL * 1024 * 1024;

    struct UploadItem {
        QUrl url;
        QByteArray data;
        QString contentType;
    };

    struct DownloadAssetSpec {
        AssetHash hash;
        QString mime;
        qint64 size = 0;
        QUrl url;
    };

    explicit TransferManager(QNetworkAccessManager* nam, QString cacheDir = {},
                             qint64 maxCacheBytes = DefaultMaxCacheBytes,
                             QObject* parent = nullptr);
    ~TransferManager() override;

    static QString defaultCacheDir();
    QString cacheDir() const { return m_cacheDir; }

    void uploadBatch(QVector<UploadItem> items,
                     std::function<void(double)> progress,
                     std::function<void(CloudError)> done);

    void downloadBoard(const QString& boardId, int version, const QUrl& manifestUrl,
                       QVector<DownloadAssetSpec> assets,
                       std::function<void(double)> progress,
                       std::function<void(BoardSnapshot, AssetMap, CloudError)> done);

    // Fetch a single SHA-256-verified asset using the shared LRU disk cache (used by Live Rooms).
    void fetchAsset(const AssetHash& hash, const QString& mime, qint64 expectedSize, const QUrl& url,
                    std::function<void(QByteArray data, CloudError)> done);

    void cancelAll();
    void clearCache();

private:
    struct UploadBatch;
    struct DownloadBatch;

    QString bundleCachePath(const QString& boardId, int version) const;
    QString assetCachePath(const AssetHash& hash) const;
    std::optional<QByteArray> readCacheFile(const QString& path) const;
    void writeCacheFile(const QString& path, const QByteArray& bytes) const;
    void evictCacheIfNeeded() const;

    void pumpUploadBatch(const std::shared_ptr<UploadBatch>& batch);
    void failUploadBatch(const std::shared_ptr<UploadBatch>& batch, const CloudError& err);
    void pumpDownloadBatch(const std::shared_ptr<DownloadBatch>& batch);
    void failDownloadBatch(const std::shared_ptr<DownloadBatch>& batch, const CloudError& err);
    void finishDownloadBatch(const std::shared_ptr<DownloadBatch>& batch);

    static CloudError mapTransferError(QNetworkReply* reply, int httpStatus);

    QNetworkAccessManager* m_nam = nullptr;
    QString m_cacheDir;
    qint64 m_maxCacheBytes = DefaultMaxCacheBytes;

    QVector<std::shared_ptr<UploadBatch>> m_activeUploads;
    QVector<std::shared_ptr<DownloadBatch>> m_activeDownloads;
};

}  // namespace wb
