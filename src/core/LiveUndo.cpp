#include "LiveUndo.h"
#include <QHash>
#include <algorithm>

namespace wb {

void LiveUndoStack::clear() {
    m_undo.clear();
    m_redo.clear();
}

void LiveUndoStack::record(const Command& delta) {
    if (delta.changes.isEmpty() && !delta.style.has_value()) return;
    m_redo.clear();

    if (!delta.mergeKey.isEmpty() && !m_undo.isEmpty() && m_undo.last().mergeKey == delta.mergeKey) {
        Command& last = m_undo.last();
        QHash<ObjectId, qsizetype> at;
        const auto idOf = [](const Change& x) { return x.after ? x.after->id : x.before->id; };
        for (qsizetype i = 0; i < last.changes.size(); ++i) at.insert(idOf(last.changes[i]), i);
        for (const Change& ch : delta.changes) {
            const auto it = at.constFind(idOf(ch));
            if (it != at.constEnd()) last.changes[*it].after = ch.after;
            else last.changes << ch;
        }
        last.changes.removeIf([](const Change& x) { return !x.before && !x.after; });
        if (delta.style) {
            last.style = last.style
                ? std::make_pair(last.style->first, delta.style->second)
                : *delta.style;
        }
        if (last.changes.isEmpty() && !last.style) m_undo.removeLast();
        return;
    }

    m_undo.append(delta);
    if (m_undo.size() > MaxDepth) m_undo.removeFirst();
}

LiveUndoResult LiveUndoStack::popUndo(const Document& doc, const QSet<ObjectId>& lockedByOthers) {
    LiveUndoResult res;
    if (m_undo.isEmpty()) return res;

    const Command orig = m_undo.takeLast();
    Command inv;
    inv.label = orig.label;

    bool hitLocked = false;
    bool hitDeleted = false;

    for (qsizetype i = orig.changes.size() - 1; i >= 0; --i) {
        const Change& ch = orig.changes[i];
        const ObjectId id = ch.after ? ch.after->id : ch.before ? ch.before->id : ObjectId();
        if (id.isNull()) continue;

        if (lockedByOthers.contains(id)) {
            hitLocked = true;
            continue;
        }

        const ObjectPtr cur = doc.object(id);
        if (!ch.before && ch.after) {
            // I added this object -> undo deletes it if it still exists.
            if (!cur) {
                hitDeleted = true;
                continue;
            }
            inv.changes.append(Change{cur, nullptr});
        } else if (ch.before && !ch.after) {
            // I deleted this object -> undo restores my before snapshot.
            inv.changes.append(Change{cur, ch.before});
        } else if (ch.before && ch.after) {
            // I modified this object -> skip if another peer already deleted it.
            if (!cur) {
                hitDeleted = true;
                continue;
            }
            inv.changes.append(Change{cur, ch.before});
        }
    }

    if (orig.style.has_value()) {
        if (doc.style() != orig.style->first) {
            inv.style = std::make_pair(doc.style(), orig.style->first);
        }
    }

    res.skippedConflict = hitLocked || hitDeleted;
    if (hitLocked) {
        res.notice = QStringLiteral("Skipped item currently being edited by another participant.");
    } else if (hitDeleted) {
        res.notice = QStringLiteral("Skipped item already removed by another participant.");
    }

    if (!inv.changes.isEmpty() || inv.style.has_value()) {
        res.applied = true;
        res.command = std::move(inv);
        m_redo.append(orig);
        if (m_redo.size() > MaxDepth) m_redo.removeFirst();
    }
    return res;
}

LiveUndoResult LiveUndoStack::popRedo(const Document& doc, const QSet<ObjectId>& lockedByOthers) {
    LiveUndoResult res;
    if (m_redo.isEmpty()) return res;

    const Command orig = m_redo.takeLast();
    Command fwd;
    fwd.label = orig.label;

    bool hitLocked = false;
    bool hitDeleted = false;

    for (const Change& ch : orig.changes) {
        const ObjectId id = ch.after ? ch.after->id : ch.before ? ch.before->id : ObjectId();
        if (id.isNull()) continue;

        if (lockedByOthers.contains(id)) {
            hitLocked = true;
            continue;
        }

        const ObjectPtr cur = doc.object(id);
        if (!ch.before && ch.after) {
            // Re-add my object.
            fwd.changes.append(Change{cur, ch.after});
        } else if (ch.before && !ch.after) {
            // Re-delete if still present.
            if (!cur) {
                hitDeleted = true;
                continue;
            }
            fwd.changes.append(Change{cur, nullptr});
        } else if (ch.before && ch.after) {
            // Re-apply modification if object still exists.
            if (!cur) {
                hitDeleted = true;
                continue;
            }
            fwd.changes.append(Change{cur, ch.after});
        }
    }

    if (orig.style.has_value()) {
        if (doc.style() != orig.style->second) {
            fwd.style = std::make_pair(doc.style(), orig.style->second);
        }
    }

    res.skippedConflict = hitLocked || hitDeleted;
    if (hitLocked) {
        res.notice = QStringLiteral("Skipped item currently being edited by another participant.");
    } else if (hitDeleted) {
        res.notice = QStringLiteral("Skipped item already removed by another participant.");
    }

    if (!fwd.changes.isEmpty() || fwd.style.has_value()) {
        res.applied = true;
        res.command = std::move(fwd);
        m_undo.append(orig);
        if (m_undo.size() > MaxDepth) m_undo.removeFirst();
    }
    return res;
}

}  // namespace wb
