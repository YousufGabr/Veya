// In-memory read-only IBoardSession used to preview shared boards on BoardScreen without touching local disk.
#pragma once
#include "Storage.h"
#include <QMutex>

namespace wb {

class MemoryAssetStore final : public IAssetStore {
public:
    explicit MemoryAssetStore(AssetMap initial = {});

    AssetHash put(const QByteArray& data, const QString& mime) override;
    QByteArray get(const AssetHash& hash) const override;
    QString mime(const AssetHash& hash) const override;
    AssetMap all() const;

private:
    mutable QMutex m_mutex;
    AssetMap m_assets;
};

class PreviewSession final : public IBoardSession {
    Q_OBJECT
public:
    explicit PreviewSession(const BoardSnapshot& snapshot, const AssetMap& assets, QObject* parent = nullptr);

    QUuid boardId() const override;
    bool readOnly() const override;
    Document& document() override;
    IAssetStore& assets() override;
    QString title() const override;
    QVector<PenProfile> pens() const override;
    void setPens(QVector<PenProfile>) override;
    Viewport viewport() const override;
    void setViewport(Viewport) override;
    void setThumbnail(const QImage&) override;
    BoardSnapshot snapshot() const override;
    SaveState saveState() const override;
    QString saveError() const override;
    bool saveCopyTo(const QString& path) override;
    bool flush(int timeoutMs) override;

private:
    QUuid m_boardId;
    QString m_title;
    QVector<PenProfile> m_pens;
    Viewport m_viewport;
    Document m_document;
    MemoryAssetStore m_assets;
};

}  // namespace wb
