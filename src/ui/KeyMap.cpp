#include "KeyMap.h"
#include <QKeySequence>
#include <algorithm>

namespace wb {
const QVector<ShortcutDef>& shortcutTable() {
    constexpr auto C = Qt::ControlModifier, A = Qt::AltModifier, S = Qt::ShiftModifier;
    static const QVector<ShortcutDef> table{
        {"undo", {C | Qt::Key_Z}, true},
        {"redo", {C | Qt::Key_Y, (C | S) | Qt::Key_Z}, true},
        {"copy", {C | Qt::Key_C}},
        {"cut", {C | Qt::Key_X}},
        {"paste", {C | Qt::Key_V}},
        {"duplicate", {C | Qt::Key_D}},
        {"selectAll", {C | Qt::Key_A}},
        {"bold", {C | Qt::Key_B}},
        {"italic", {C | Qt::Key_I}},
        {"underline", {C | Qt::Key_U}},
        {"select", {A | Qt::Key_S}},
        {"pen", {A | Qt::Key_W}},
        {"highlighter", {A | Qt::Key_H}},
        {"eraser", {A | Qt::Key_X}},
        {"arrow", {A | Qt::Key_A}},
        {"doubleArrow", {(A | S) | Qt::Key_A}},
        {"zoomIn", {A | Qt::Key_Plus}, true},
        {"zoomOut", {A | Qt::Key_Minus}, true},
        {"zoom100", {C | Qt::Key_0}},
        {"rotateLeft", {A | Qt::Key_Left}, true},
        {"rotateRight", {A | Qt::Key_Right}, true},
        {"toFront", {(C | S) | Qt::Key_BracketRight}},
        {"toBack", {(C | S) | Qt::Key_BracketLeft}},
        {"export", {C | Qt::Key_E}},
    };
    return table;
}

QKeyCombination normalKey(const QKeyEvent& e) {
    int key = e.key();
    Qt::KeyboardModifiers mods = e.modifiers() & ~(Qt::KeypadModifier | Qt::GroupSwitchModifier);
    if (key > 0x7f && key < 0x01000000) {               // a letter of another script: use the key's position
        const quint32 vk = e.nativeVirtualKey();
        if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) key = int(vk);
        else if (vk == 0xDB) key = Qt::Key_BracketLeft;  // VK_OEM_4
        else if (vk == 0xDD) key = Qt::Key_BracketRight; // VK_OEM_6
        else if (vk == 0xBB) key = Qt::Key_Plus;
        else if (vk == 0xBD) key = Qt::Key_Minus;
    }
    switch (key) {
    case Qt::Key_BraceLeft: key = Qt::Key_BracketLeft; break;
    case Qt::Key_BraceRight: key = Qt::Key_BracketRight; break;
    case Qt::Key_Equal:
    case Qt::Key_Plus: key = Qt::Key_Plus; mods &= ~Qt::ShiftModifier; break;
    case Qt::Key_Underscore:
    case Qt::Key_Minus: key = Qt::Key_Minus; mods &= ~Qt::ShiftModifier; break;
    default: break;
    }
    return QKeyCombination(mods, Qt::Key(key));
}

const ShortcutDef* findShortcut(const QKeyEvent& e) {
    const QKeyCombination k = normalKey(e);
    const auto& t = shortcutTable();
    const auto it = std::find_if(t.begin(), t.end(), [&](const ShortcutDef& d) { return d.keys.contains(k); });
    return it == t.end() ? nullptr : &*it;
}

QString shortcutText(const QString& id) {
    for (const auto& d : shortcutTable())
        if (id == QLatin1StringView(d.id)) return QKeySequence(d.keys.first()).toString(QKeySequence::NativeText);
    return {};
}
}  // namespace wb
