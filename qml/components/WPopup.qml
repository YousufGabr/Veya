import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import ".."

// A popup over the canvas. A press elsewhere closes it and still reaches the canvas, so that a stroke can
// start at once. "opener" is the button that toggles it.
T.Popup {
    id: p
    property Item opener
    property bool above: true             // of the opener
    property bool exclusive: false        // nothing else can be pressed meanwhile; for screens without a canvas
    property bool counted
    property string name
    padding: 14; margins: 8
    implicitWidth: contentWidth + leftPadding + rightPadding
    implicitHeight: contentHeight + topPadding + bottomPadding
    // While it fades out it stays where it was, even if its bar has already moved with a new selection.
    property bool leaving
    property point left
    parent: leaving ? T.Overlay.overlay : opener
    x: leaving ? left.x : opener ? Math.round((opener.width - width) / 2) : 0
    y: leaving ? left.y : !opener ? 0 : above ? edge.y - height - 8 : edge.y + edge.height + 8
    // The bar the opener is in, or the opener itself, seen from the opener.
    readonly property rect edge: {
        if (!opener || !visible) return Qt.rect(0, 0, 0, 0)
        for (let i = opener; i; i = i.parent)
            if (i instanceof Panel && i.height < 80) return opener.mapFromItem(i, 0, 0, i.width, i.height)
        return Qt.rect(0, 0, opener.width, opener.height)
    }
    focus: true
    modal: exclusive
    dim: false
    closePolicy: exclusive ? T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside : T.Popup.CloseOnEscape
    background: Panel { Accessible.role: Accessible.PopupMenu; Accessible.name: p.name }
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast } }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.fast } }
    function toggle(from) {
        if (opened && from === opener) { close(); return }
        opener = from
        open()
    }
    onAboutToShow: { leaving = false; if (!counted) { counted = true; Events.opened(false) } }
    onAboutToHide: {
        uncount()
        const over = background.T.Overlay.overlay
        if (!over) return
        left = background.mapToItem(over, 0, 0)
        leaving = true
    }
    onClosed: leaving = false
    function uncount() { if (counted) { counted = false; Events.closed(false) } }
    Component.onDestruction: uncount()
    function holds(item, scene) {
        if (!item) return false
        const at = item.mapFromItem(null, scene.x, scene.y)
        return at.x >= 0 && at.y >= 0 && at.x <= item.width && at.y <= item.height
    }
    property Connections watch: Connections {
        target: Events
        enabled: p.visible && !p.exclusive
        function onPressed(scene) { if (!p.holds(p.background, scene) && !p.holds(p.opener, scene)) p.close() }
        function onClosePopups() { p.close() }
    }
}
