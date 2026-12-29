// The open board. Main thread only. Every change goes through apply().
#pragma once
#include "Model.h"
#include <QObject>
#include <QSet>
#include <memory>
#include <utility>

namespace wb {

struct Change {
    ObjectPtr before, after;   // no before = added, no after = deleted
};
struct Command {
    QString label;
    QVector<Change> changes;
    std::optional<std::pair<BoardStyle, BoardStyle>> style;  // before, after
    QString mergeKey;          // same non-empty key as the previous step: joined into one undo step
};

class Document : public QObject {
    Q_OBJECT
public:
    explicit Document(QObject* parent = nullptr);
    ~Document() override;

    void load(const BoardSnapshot&);   // clears history
    BoardSnapshot snapshot() const;    // cheap: shares objects. Title, pens, view as loaded
    QUuid boardId() const;
    ObjectPtr object(ObjectId) const;
    int count() const;
    QVector<ObjectPtr> inOrder() const;
    QVector<ObjectPtr> query(const QRectF& world) const;  // worldBounds touches the area, in z order
    QRectF contentBounds() const;
    BoardStyle style() const;

    // The only way to change a board. Stamps created, modified and revision, and fills an empty z.
    // "before" is taken from the document by id, so callers may leave it out for changed objects.
    void apply(Command);
    // Applies a remote collaborative delta without touching undo/redo history. Preserves remote z/timestamps/revision.
    void applyRemote(Command);
    bool applyingRemote() const;
    bool canUndo() const;
    bool canRedo() const;
    void undo();
    void redo();
    QString undoLabel() const;

    QByteArray zTop() const;           // key above everything
    QByteArray zBottom() const;        // key below everything
    static QByteArray zBetween(const QByteArray& a, const QByteArray& b);  // empty = open end

signals:
    void changed(const wb::Command& delta);        // for apply, undo, redo and applyRemote, as it took effect
    void localChanged(const wb::Command& delta);   // only for apply, undo and redo
    void remoteChanged(const wb::Command& delta);  // only for applyRemote
    void historyChanged();
    void reset();                                  // after load

private:
    struct Private;
    std::unique_ptr<Private> d;
};

class Selection : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    QSet<ObjectId> ids() const { return m_ids; }
    bool isEmpty() const { return m_ids.isEmpty(); }
    void set(QSet<ObjectId> ids) { if (ids != m_ids) { m_ids = std::move(ids); emit changed(); } }
    void clear() { set({}); }
signals:
    void changed();
private:
    QSet<ObjectId> m_ids;
};

}  // namespace wb
