// An open board: joins the document with its store. Main thread.
#pragma once
#include "BoardStore.h"

namespace wb {

class BoardSession final : public IBoardSession {
    Q_OBJECT
public:
    // Called while closing, when the last changes could not be written. Returns true if they are safe elsewhere.
    using Rescue = std::function<bool(BoardSession&)>;
    using Closed = std::function<void(const BoardSession&)>;

    // On failure the session stays empty and must be thrown away.
    BoardSession(QUuid id, const QString& path, const QString& tempFolder, const QString& backupFolder);
    ~BoardSession() override;
    OpenedFile open(const QVector<PenProfile>& defaultPens);   // the content is moved into the session
    void setCallbacks(Rescue r, Closed c) { m_rescue = std::move(r); m_closed = std::move(c); }

    QUuid boardId() const override { return m_id; }
    bool readOnly() const override { return m_readOnly; }
    Document& document() override { return m_document; }
    IAssetStore& assets() override { return *m_store; }
    QString title() const override { return m_title; }
    QVector<PenProfile> pens() const override { return m_pens; }
    void setPens(QVector<PenProfile>) override;
    Viewport viewport() const override { return m_view; }
    void setViewport(Viewport) override;
    void setThumbnail(const QImage&) override;
    BoardSnapshot snapshot() const override;
    SaveState saveState() const override { return m_state; }
    QString saveError() const override { return m_error; }
    bool saveCopyTo(const QString& path) override;
    bool flush(int timeoutMs) override;

    void setTitle(const QString&);
    bool titleChangedHere() const { return m_renamed; }
    qint64 modified() const { return m_modified; }
    QByteArray thumbnail() const { return m_thumbnail; }
    void setThumbnailFromFile(const QByteArray& png) { m_thumbnail = png; }
    QString path() const { return m_path; }
    QString writeComplete(const QString& path, QUuid id, const QString& title, bool replace, int* missing);   // empty = success
    BoardStore& store() { return *m_store; }

private:
    void send(Batch);
    void updateState();
    QUuid m_id;
    QString m_path, m_title, m_error;
    qint64 m_created = 0, m_modified = 0;
    QVector<PenProfile> m_pens;
    Viewport m_view;
    QByteArray m_thumbnail;               // PNG
    bool m_readOnly = false, m_renamed = false, m_open = false;
    SaveState m_state = SaveState::Saved;
    Document m_document;
    std::unique_ptr<BoardStore> m_store;
    Rescue m_rescue;
    Closed m_closed;
};

}  // namespace wb
