// Access to a board's files from worker threads that ends for good when the board closes.
#pragma once
#include "Storage.h"
#include <QMutex>

namespace wb::content {

class StoreUse {
public:
    explicit StoreUse(IAssetStore& s) : m_store(&s) {}
    QByteArray get(const AssetHash& h) { const QMutexLocker l(&m_mutex); return m_store ? m_store->get(h) : QByteArray(); }
    bool pending(const AssetHash& h) { const QMutexLocker l(&m_mutex); return m_store && m_store->pending(h); }
    AssetHash put(const QByteArray& d, const QString& mime) { const QMutexLocker l(&m_mutex); return m_store ? m_store->put(d, mime) : AssetHash(); }
    bool closed() const { const QMutexLocker l(&m_mutex); return !m_store; }
    void close() { const QMutexLocker l(&m_mutex); m_store = nullptr; }  // waits for a running get or put
private:
    mutable QMutex m_mutex;
    IAssetStore* m_store;
};

}  // namespace wb::content
