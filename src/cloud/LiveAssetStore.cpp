#include "LiveAssetStore.h"
#include "ExifStrip.h"
#include <QCryptographicHash>
#include <QMetaObject>
#include <QPointer>

namespace wb {

LiveAssetStore::LiveAssetStore(UploadFn uploadFn, DownloadFn downloadFn, AssetMap initial,
                               QObject* parent)
    : ILiveAssetStore(parent)
    , m_uploadFn(std::move(uploadFn))
    , m_downloadFn(std::move(downloadFn))
    , m_loaded(std::move(initial)) {}

AssetHash LiveAssetStore::put(const QByteArray& data, const QString& mime) {
    const QByteArray clean = stripAssetMetadata(data, mime);
    const AssetHash hash = QCryptographicHash::hash(clean, QCryptographicHash::Sha256);

    bool needUpload = false;
    {
        const QMutexLocker lock(&m_mutex);
        if (!m_loaded.contains(hash)) {
            m_loaded.insert(hash, {clean, mime});
        }
        ShareAssetMeta meta{hash, mime, qint64(clean.size())};
        if (!m_knownRemote.contains(hash)) {
            m_knownRemote.insert(hash, meta);
            m_newlyAdded.append(meta);
            if (!m_uploading.contains(hash)) {
                m_uploading.insert(hash);
                needUpload = true;
            }
        }
    }

    if (needUpload && m_uploadFn) {
        QMetaObject::invokeMethod(
            this,
            [this, hash, clean, mime] { startUpload(hash, clean, mime); },
            Qt::QueuedConnection);
    }
    return hash;
}

QByteArray LiveAssetStore::get(const AssetHash& hash) const {
    bool triggerFetch = false;
    QByteArray found;
    {
        const QMutexLocker lock(&m_mutex);
        const auto it = m_loaded.constFind(hash);
        if (it != m_loaded.constEnd()) {
            found = it->first;
        } else if (m_knownRemote.contains(hash) && !m_downloading.contains(hash)) {
            triggerFetch = true;
        }
    }

    if (triggerFetch && m_downloadFn) {
        auto* self = const_cast<LiveAssetStore*>(this);
        QMetaObject::invokeMethod(
            self,
            [self, hash] { self->startDownload(hash); },
            Qt::QueuedConnection);
    }
    return found;
}

QString LiveAssetStore::mime(const AssetHash& hash) const {
    const QMutexLocker lock(&m_mutex);
    if (const auto it = m_loaded.constFind(hash); it != m_loaded.constEnd()) {
        return it->second;
    }
    if (const auto it = m_knownRemote.constFind(hash); it != m_knownRemote.constEnd()) {
        return it->mime;
    }
    return {};
}

void LiveAssetStore::registerRemoteAssets(const QVector<ShareAssetMeta>& assets) {
    const QMutexLocker lock(&m_mutex);
    for (const auto& a : assets) {
        if (a.hash.size() == 32 && !m_knownRemote.contains(a.hash)) {
            m_knownRemote.insert(a.hash, a);
        }
    }
}

void LiveAssetStore::onRemoteAssetCommitted(const ShareAssetMeta& asset) {
    if (asset.hash.size() != 32) return;
    bool shouldDownload = false;
    {
        const QMutexLocker lock(&m_mutex);
        if (!m_knownRemote.contains(asset.hash)) {
            m_knownRemote.insert(asset.hash, asset);
        }
        shouldDownload = !m_loaded.contains(asset.hash) && !m_downloading.contains(asset.hash);
    }
    if (shouldDownload) {
        startDownload(asset.hash);
    }
}

void LiveAssetStore::fetchAllMissing(std::function<void(CloudError)> cb) {
    QVector<AssetHash> missing;
    {
        const QMutexLocker lock(&m_mutex);
        for (auto it = m_knownRemote.constBegin(); it != m_knownRemote.constEnd(); ++it) {
            if (!m_loaded.contains(it.key())) {
                missing.append(it.key());
            }
        }
    }

    if (missing.isEmpty()) {
        if (cb) cb({});
        return;
    }

    struct Tracker {
        int remaining = 0;
        CloudError firstError;
        std::function<void(CloudError)> done;
    };
    auto tracker = std::make_shared<Tracker>();
    tracker->remaining = int(missing.size());
    tracker->done = std::move(cb);

    for (const AssetHash& hash : missing) {
        {
            const QMutexLocker lock(&m_mutex);
            if (m_loaded.contains(hash)) {
                if (--tracker->remaining == 0 && tracker->done) {
                    auto fn = std::move(tracker->done);
                    fn(tracker->firstError);
                }
                continue;
            }
            m_waiters[hash].append([tracker](CloudError err) {
                if (err && !tracker->firstError) tracker->firstError = err;
                if (--tracker->remaining == 0 && tracker->done) {
                    auto fn = std::move(tracker->done);
                    fn(tracker->firstError);
                }
            });
        }
        startDownload(hash);
    }
}

AssetMap LiveAssetStore::allLoadedAssets() const {
    const QMutexLocker lock(&m_mutex);
    return m_loaded;
}

QVector<ShareAssetMeta> LiveAssetStore::takeNewlyAddedMetas() {
    const QMutexLocker lock(&m_mutex);
    return std::exchange(m_newlyAdded, {});
}

void LiveAssetStore::startUpload(const AssetHash& hash, const QByteArray& data, const QString& mime) {
    if (!m_uploadFn) {
        const QMutexLocker lock(&m_mutex);
        m_uploading.remove(hash);
        return;
    }
    const QPointer<LiveAssetStore> self(this);
    m_uploadFn(hash, data, mime, [self, hash](CloudError err) {
        if (!self) return;
        {
            const QMutexLocker lock(&self->m_mutex);
            self->m_uploading.remove(hash);
            if (err) {
                self->m_knownRemote.remove(hash);
            }
        }
        if (err) {
            emit self->assetUploadFailed(err.message.isEmpty()
                                             ? QStringLiteral("Failed to upload live room asset.")
                                             : err.message);
        }
    });
}

void LiveAssetStore::startDownload(const AssetHash& hash) {
    ShareAssetMeta meta;
    {
        QMutexLocker lock(&m_mutex);
        if (m_loaded.contains(hash)) {
            lock.unlock();
            notifyWaiters(hash, {});
            return;
        }
        if (m_downloading.contains(hash)) return;
        const auto it = m_knownRemote.constFind(hash);
        if (it == m_knownRemote.constEnd()) {
            lock.unlock();
            notifyWaiters(hash, {CloudErrorCode::NotFound, QStringLiteral("Unknown room asset.")});
            return;
        }
        meta = *it;
        m_downloading.insert(hash);
    }

    if (!m_downloadFn) {
        {
            const QMutexLocker lock(&m_mutex);
            m_downloading.remove(hash);
        }
        notifyWaiters(hash, {CloudErrorCode::Offline, QStringLiteral("Asset download unavailable.")});
        return;
    }

    const QPointer<LiveAssetStore> self(this);
    m_downloadFn(meta, [self, hash, mime = meta.mime](QByteArray bytes, CloudError err) {
        if (!self) return;
        {
            const QMutexLocker lock(&self->m_mutex);
            self->m_downloading.remove(hash);
            if (!err) {
                self->m_loaded.insert(hash, {std::move(bytes), mime});
            }
        }
        if (!err) {
            emit self->assetReady(hash);
        }
        self->notifyWaiters(hash, err);
    });
}

void LiveAssetStore::notifyWaiters(const AssetHash& hash, const CloudError& err) {
    QVector<std::function<void(CloudError)>> waiters;
    {
        const QMutexLocker lock(&m_mutex);
        waiters = m_waiters.take(hash);
    }
    for (auto& fn : waiters) {
        if (fn) fn(err);
    }
}

}  // namespace wb
