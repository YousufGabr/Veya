import QtQuick
import QtQuick.Templates as T
import ".."

// model: list of texts, or of { text, value } with textRole and valueRole set here.
T.ComboBox {
    id: c
    property string name
    property var value                    // selects the entry with this value
    signal chosen(var value)
    textRole: "text"; valueRole: "value"
    implicitWidth: 220; implicitHeight: Theme.field
    leftPadding: 14; rightPadding: 36
    font.pixelSize: Theme.fontSize
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Accessible.role: Accessible.ComboBox
    Accessible.name: name
    currentIndex: { for (let i = 0; i < count; ++i) if (model[i].value === value) return i; return -1 }
    onActivated: index => {
        const v = model[index].value
        chosen(v)
        currentIndex = Qt.binding(() => { for (let i = 0; i < count; ++i) if (model[i].value === value) return i; return -1 })
    }
    contentItem: Text { text: c.displayText; font: c.font; color: Theme.text; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight }
    indicator: Icon { name: "chevron-down"; size: 18; color: Theme.subtle; x: c.width - 30; y: Math.round((c.height - 18) / 2); rotation: c.popup.visible ? 180 : 0; Behavior on rotation { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } } }
    background: Rectangle {
        radius: height / 2
        color: c.hovered ? Theme.hover : Theme.surface
        border { width: 1; color: c.hovered || c.popup.visible ? Theme.accent : Theme.line }
        Behavior on color { ColorAnimation { duration: Theme.fast } }
        Behavior on border.color { ColorAnimation { duration: Theme.fast } }
        FocusRing { visible: c.visualFocus }
    }
    delegate: T.ItemDelegate {
        id: entry
        required property var modelData
        required property int index
        width: ListView.view ? ListView.view.width : 0
        height: Theme.field
        highlighted: c.highlightedIndex === index
        Accessible.name: modelData.text
        contentItem: Text { leftPadding: 10; text: entry.modelData.text; font: c.font; color: Theme.text; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight }
        background: Rectangle { radius: Theme.smallRadius; color: entry.highlighted ? Theme.hover : c.currentIndex === entry.index ? Theme.accentSoft : "transparent" }
    }
    popup: T.Popup {
        y: c.height + 4
        width: c.width
        height: Math.min(list.contentHeight + 12, 320)
        padding: 6; margins: 8
        contentItem: ListView { id: list; clip: true; implicitHeight: contentHeight; model: c.popup.visible ? c.delegateModel : null; currentIndex: c.highlightedIndex }
        background: Panel {}
        transformOrigin: T.Popup.Top
        enter: Transition { ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
            NumberAnimation { property: "scale"; from: 0.94; to: 1; duration: Theme.normal; easing.type: Easing.OutCubic }
        } }
        exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.fast } }
    }
}
