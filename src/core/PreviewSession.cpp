#include "PreviewSession.h"
#include <QCryptographicHash>
#include <algorithm>

namespace wb {

MemoryAssetStore::MemoryAssetStore(AssetMap initial) : m_assets(std::move(initial)) {}

AssetHash MemoryAssetStore::put(const QByteArray& data, const QString& mime) {
    const AssetHash hash = QCryptographicHash::hash(data, QCryptographicHash::Sha256);
    const QMutexLocker lock(&m_mutex);
    if (!m_assets.contains(hash)) {
        m_assets.insert(hash, {data, mime});
    }
    return hash;
}

QByteArray MemoryAssetStore::get(const AssetHash& hash) const {
    const QMutexLocker lock(&m_mutex);
    return m_assets.value(hash).first;
}

QString MemoryAssetStore::mime(const AssetHash& hash) const {
    const QMutexLocker lock(&m_mutex);
    return m_assets.value(hash).second;
}

AssetMap MemoryAssetStore::all() const {
    const QMutexLocker lock(&m_mutex);
    return m_assets;
}

PreviewSession::PreviewSession(const BoardSnapshot& snapshot, const AssetMap& assets, QObject* parent)
    : IBoardSession(parent)
    , m_boardId(snapshot.boardId)
    , m_title(snapshot.title)
    , m_pens(snapshot.pens)
    , m_viewport(snapshot.view)
    , m_assets(assets) {
    m_document.load(snapshot);
}

QUuid PreviewSession::boardId() const { return m_boardId; }
bool PreviewSession::readOnly() const { return true; }
Document& PreviewSession::document() { return m_document; }
IAssetStore& PreviewSession::assets() { return m_assets; }
QString PreviewSession::title() const { return m_title; }
QVector<PenProfile> PreviewSession::pens() const { return m_pens; }
void PreviewSession::setPens(QVector<PenProfile>) {}
Viewport PreviewSession::viewport() const { return m_viewport; }

void PreviewSession::setViewport(Viewport v) {
    v.zoom = std::clamp(v.zoom, MinZoom, MaxZoom);
    m_viewport = v;
}

void PreviewSession::setThumbnail(const QImage&) {}

BoardSnapshot PreviewSession::snapshot() const {
    BoardSnapshot s = m_document.snapshot();
    s.boardId = m_boardId;
    s.title = m_title;
    s.pens = m_pens;
    s.view = m_viewport;
    return s;
}

SaveState PreviewSession::saveState() const { return SaveState::Saved; }
QString PreviewSession::saveError() const { return {}; }
bool PreviewSession::saveCopyTo(const QString&) { return false; }
bool PreviewSession::flush(int) { return true; }

}  // namespace wb
