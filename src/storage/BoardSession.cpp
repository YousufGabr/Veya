#include "BoardSession.h"
#include "Paths.h"
#include <QDateTime>
#include <cmath>

namespace wb {

BoardSession::BoardSession(QUuid id, const QString& path, const QString& temp, const QString& backups) : m_id(id), m_path(path) {
    m_store = std::make_unique<BoardStore>(BoardStore::Config{path, temp, backups, [this] {
        // The store lives shorter than this object, and queued calls end with it.
        QMetaObject::invokeMethod(this, &BoardSession::updateState, Qt::QueuedConnection);
    }});
}

OpenedFile BoardSession::open(const QVector<PenProfile>& defaultPens) {
    OpenedFile r = m_store->open();
    if (r.problem != OpenProblem::None) return r;
    BoardSnapshot& s = r.content.snapshot;
    s.boardId = m_id;
    if (s.pens.isEmpty()) s.pens = defaultPens;
    if (s.title.isEmpty()) s.title = tr("Untitled board");
    m_title = s.title; m_pens = s.pens; m_view = s.view; m_created = s.created; m_modified = s.modified;
    m_readOnly = r.readOnly;
    m_document.load(s);
    r.content = {};
    m_open = true;
    connect(&m_document, &Document::changed, this, [this](const Command& c) {
        Batch b;
        for (const Change& ch : c.changes) {
            if (ch.after) b.objects.insert(ch.after->id, ch.after);
            else if (ch.before) b.objects.insert(ch.before->id, nullptr);
        }
        if (c.style) b.style = c.style->second;
        b.modified = m_modified = QDateTime::currentMSecsSinceEpoch();
        send(std::move(b));
    });
    return r;
}

BoardSession::~BoardSession() {
    if (m_open) {
        bool safe = m_store->flush(-1);
        if (!safe && m_rescue && !m_readOnly) safe = m_rescue(*this);
        if (safe && !m_readOnly) m_store->removeUnusedAssets(usedAssets(m_document.inOrder()));
    }
    m_store.reset();
    if (m_open && m_closed) m_closed(*this);
}

void BoardSession::send(Batch b) {
    m_store->write(std::move(b));
    updateState();
}
void BoardSession::updateState() {
    if (!m_store) return;
    const SaveState s = m_store->state();
    const QString e = s == SaveState::Failing ? m_store->error() : QString();
    if (s == m_state && e == m_error) return;
    m_state = s;
    m_error = e;
    emit saveStateChanged();
}

void BoardSession::setPens(QVector<PenProfile> p) {
    if (p.isEmpty() || p.size() > MaxPens || p == m_pens) return;
    m_pens = std::move(p);
    Batch b;
    b.pens = m_pens;
    send(std::move(b));
    emit pensChanged();
}
void BoardSession::setViewport(Viewport v) {
    if (!std::isfinite(v.center.x()) || !std::isfinite(v.center.y()) || !std::isfinite(v.zoom)) return;
    v.zoom = std::clamp(v.zoom, MinZoom, MaxZoom);
    if (v.center == m_view.center && v.zoom == m_view.zoom) return;
    m_view = v;
    Batch b;
    b.view = v;
    send(std::move(b));
}
void BoardSession::setThumbnail(const QImage& i) {
    m_thumbnail = encodeThumbnail(i);
    Batch b;
    b.thumbnail = m_thumbnail;
    send(std::move(b));
}
void BoardSession::setTitle(const QString& t) {
    if (t == m_title) return;
    m_title = t;
    m_renamed = true;
    Batch b;
    b.title = t;
    send(std::move(b));
    emit titleChanged();
}
BoardSnapshot BoardSession::snapshot() const {
    BoardSnapshot s = m_document.snapshot();
    s.boardId = m_id; s.title = m_title; s.pens = m_pens; s.view = m_view; s.created = m_created; s.modified = m_modified;
    return s;
}
bool BoardSession::flush(int timeoutMs) {
    const bool ok = m_store->flush(std::max(0, timeoutMs));
    updateState();
    return ok;
}

QString BoardSession::writeComplete(const QString& path, QUuid id, const QString& title, bool replace, int* missing) {
    BoardSnapshot s = snapshot();
    s.boardId = id;
    s.title = title;
    return writeBoardFile(path, s, [this](const AssetHash& h) { return std::pair(m_store->get(h), m_store->mime(h)); },
                          m_thumbnail, replace, missing);
}
bool BoardSession::saveCopyTo(const QString& target) {
    const QString path = normalized(target);
    if (path.isEmpty() || samePath(path, m_path)) return false;
    if (m_store->flush(5000) && m_store->copyTo(path)) return true;   // exact, with everything this version does not know
    int missing = 0;
    const QString error = writeComplete(path, m_id, m_title, true, &missing);
    if (!error.isEmpty()) qWarning("Copy not saved: %s", qPrintable(error));
    // The copy is kept even if pictures are missing, but that is not a complete copy.
    return error.isEmpty() && !missing;
}

}  // namespace wb
