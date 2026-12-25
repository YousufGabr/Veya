// The shortcut table. Used by the window's key handling, by the hints in the interface and by the tests.
#pragma once
#include <QKeyCombination>
#include <QKeyEvent>
#include <QString>
#include <QVector>

namespace wb {
struct ShortcutDef {
    const char* id;
    QVector<QKeyCombination> keys;
    bool repeats = false;          // holding the key repeats the action
};
const QVector<ShortcutDef>& shortcutTable();
// The key as written in the table: "}" counts as "]", "=" as "+". On keyboards without Latin letters the
// position of the key decides.
QKeyCombination normalKey(const QKeyEvent&);
const ShortcutDef* findShortcut(const QKeyEvent&);
QString shortcutText(const QString& id);  // e.g. "Ctrl+Z", empty if there is none
}  // namespace wb
