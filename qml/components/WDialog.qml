import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import ".."

// A dialog in the middle of the window that blocks everything else.
T.Popup {
    id: d
    property string title
    property bool counted
    default property alias body: column.data
    property alias buttons: row.data
    parent: T.Overlay.overlay
    x: parent ? Math.round((parent.width - width) / 2) : 0
    y: parent ? Math.round((parent.height - height) / 2) : 0
    width: Math.min(440, parent ? parent.width - 32 : 440)
    height: Math.min(implicitHeight, parent ? parent.height - 32 : 1000)
    implicitHeight: head.height + column.implicitHeight + row.height + 2 * 24 + 2 * 18
    padding: 24
    modal: true; focus: true
    closePolicy: T.Popup.CloseOnEscape
    T.Overlay.modal: Rectangle {
        property bool blocksCanvas: true
        color: "#59101828"
        Behavior on opacity { NumberAnimation { duration: Theme.fast } }
    }
    background: Panel { Accessible.role: Accessible.Dialog; Accessible.name: d.title }
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.normal } }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.fast } }
    contentItem: Item {
        Text {
            id: head
            width: parent.width
            text: d.title; font { pixelSize: Theme.titleFont; weight: Font.DemiBold } color: Theme.text
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            Accessible.role: Accessible.Heading
        }
        Flickable {
            id: flick
            anchors { left: parent.left; right: parent.right; top: head.bottom; bottom: row.top; topMargin: 18; bottomMargin: 18 }
            contentHeight: column.implicitHeight
            clip: contentHeight > height
            boundsBehavior: Flickable.StopAtBounds
            interactive: contentHeight > height
            Column { id: column; width: flick.width; spacing: 14 }
        }
        Row { id: row; anchors { right: parent.right; bottom: parent.bottom } spacing: Theme.gap }
    }
    onAboutToShow: if (!counted) { counted = true; Events.opened(true) }
    onAboutToHide: uncount()
    function uncount() { if (counted) { counted = false; Events.closed(true) } }
    Component.onDestruction: uncount()
}
