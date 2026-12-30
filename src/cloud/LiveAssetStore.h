// Thread-safe lazy asset store for Live Rooms: EXIF-strips + uploads local pastes, fetches remote assets on demand.
#pragma once
#include "LiveSession.h"
#include <QHash>
#include <QMutex>
#include <QSet>
#include <vector>

namespace wb {

class LiveAssetStore final : public ILiveAssetStore {
    Q_OBJECT
public:
    using UploadFn = std::function<void(AssetHash hash, QByteArray data, QString mime,
                                        std::function<void(CloudError)> done)>;
    using DownloadFn = std::function<void(ShareAssetMeta meta,
                                          std::function<void(QByteArray data, CloudError)> done)>;

    explicit LiveAssetStore(UploadFn uploadFn, DownloadFn downloadFn, AssetMap initial = {},
                            QObject* parent = nullptr);

    // IAssetStore (thread-safe)
    AssetHash put(const QByteArray& data, const QString& mime) override;
    QByteArray get(const AssetHash& hash) const override;
    QString mime(const AssetHash& hash) const override;
    bool pending(const AssetHash& hash) const override;

    // ILiveAssetStore
    void registerRemoteAssets(const QVector<ShareAssetMeta>& assets) override;
    void onRemoteAssetCommitted(const ShareAssetMeta& asset) override;
    void fetchAllMissing(std::function<void(CloudError)> cb) override;
    AssetMap allLoadedAssets() const override;
    QVector<ShareAssetMeta> takeNewlyAddedMetas() override;

    void setRetryBaseMs(int ms) { m_retryBaseMs = ms; }

private:
    void startDownload(const AssetHash& hash);
    void startUpload(const AssetHash& hash, const QByteArray& data, const QString& mime, int attempt = 0);
    void downloadFailed(const AssetHash& hash, const CloudError& err);
    int retryDelay(int attempt) const;
    void notifyWaiters(const AssetHash& hash, const CloudError& err);

    UploadFn m_uploadFn;
    DownloadFn m_downloadFn;

    mutable QMutex m_mutex;
    AssetMap m_loaded;
    QHash<AssetHash, ShareAssetMeta> m_knownRemote;
    QVector<ShareAssetMeta> m_newlyAdded;
    QSet<AssetHash> m_uploading;
    QSet<AssetHash> m_downloading;
    // Files are announced before they are uploaded, and connections fail, so downloads are tried again.
    mutable QSet<AssetHash> m_wanted;       // asked for, but not here
    QHash<AssetHash, int> m_failures;
    QSet<AssetHash> m_arrivedMeanwhile;     // uploaded while a download that may have come too early was running
    QSet<AssetHash> m_givenUp;              // until there is news about them
    int m_retryBaseMs = 500;
    QHash<AssetHash, QVector<std::function<void(CloudError)>>> m_waiters;
};

}  // namespace wb
