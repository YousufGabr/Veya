// Per-user conflict-safe undo/redo stack for collaborative Live Rooms.
#pragma once
#include "Document.h"
#include <QSet>
#include <QVector>

namespace wb {

struct LiveUndoResult {
    Command command;
    bool applied = false;
    bool skippedConflict = false;
    QString notice;
};

class LiveUndoStack {
public:
    static constexpr int MaxDepth = 500;

    void clear();
    void record(const Command& delta);

    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    QString undoLabel() const { return m_undo.isEmpty() ? QString() : m_undo.last().label; }

    // Builds the inverse command for the user's own last edit without modifying other peers' edits.
    // Skips objects that are currently locked by another peer or already deleted by another peer.
    LiveUndoResult popUndo(const Document& doc, const QSet<ObjectId>& lockedByOthers = {});
    LiveUndoResult popRedo(const Document& doc, const QSet<ObjectId>& lockedByOthers = {});

private:
    QVector<Command> m_undo;
    QVector<Command> m_redo;
};

}  // namespace wb
