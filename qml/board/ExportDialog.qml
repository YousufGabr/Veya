import QtQuick
import Whiteboard.Ui
import ".."
import "../components"

WDialog {
    id: d
    property FilePicker files
    objectName: "exportDialog"
    title: Exports.state === "done" ? qsTr("Export finished") : qsTr("Export")
    onAboutToShow: Exports.prepare()
    onClosed: Exports.cancel()
    readonly property bool ready: Exports.state === "ready" || Exports.state === "failed"
    readonly property bool picture: Exports.format === "png" || Exports.format === "jpg"

    Column {
        visible: d.ready
        width: parent.width
        spacing: 14
        WSegments {
            objectName: "exportFormat"
            width: parent.width
            name: qsTr("Format")
            options: [{ value: "png", text: "PNG" }, { value: "jpg", text: "JPG" }, { value: "svg", text: "SVG" }, { value: "pdf", text: "PDF" }, { value: "eps", text: "EPS" }]
            value: Exports.format
            onChosen: v => Exports.format = v
        }
        Item {
            width: parent.width; height: Theme.field
            WLabel { text: qsTr("Scale"); anchors.verticalCenter: parent.verticalCenter; opacity: d.picture ? 1 : 0.45 }
            WSegments {
                objectName: "exportScale"
                anchors.right: parent.right
                width: 180
                name: qsTr("Scale")
                enabled: d.picture; opacity: enabled ? 1 : 0.45
                options: [{ value: 1, text: "1×" }, { value: 2, text: "2×" }, { value: 4, text: "4×" }]
                value: Exports.scale
                onChosen: v => Exports.scale = v
            }
        }
        Item {
            width: parent.width; height: 28
            WLabel { text: qsTr("Include the background pattern"); anchors.verticalCenter: parent.verticalCenter }
            WSwitch { objectName: "exportPattern"; anchors.right: parent.right; name: qsTr("Include the background pattern"); checked: Exports.pattern; onToggled: { Exports.pattern = checked; checked = Qt.binding(() => Exports.pattern) } }
        }
        Rectangle {
            width: parent.width; height: info.implicitHeight + 20; radius: Theme.smallRadius
            color: Theme.page
            Column {
                id: info
                x: 12; y: 10; width: parent.width - 24
                spacing: 4
                WLabel { width: parent.width; visible: text; text: Exports.sizeText }
                WLabel { width: parent.width; visible: text; text: Exports.note; subtle: Exports.possible }
            }
        }
        WLabel { width: parent.width; visible: Exports.state === "failed"; color: Theme.danger; text: Exports.result }
    }
    Column {
        visible: Exports.state === "busy"
        width: parent.width
        spacing: 12
        WLabel { text: qsTr("Exporting…") }
        Rectangle {
            width: parent.width; height: 6; radius: 3; color: Theme.line
            Accessible.role: Accessible.ProgressBar
            Accessible.name: qsTr("Progress: %1%").arg(Math.round(Exports.progress * 100))
            Rectangle { width: parent.width * Exports.progress; height: 6; radius: 3; color: Theme.accent }
        }
    }
    WLabel { visible: Exports.state === "done"; width: parent.width; text: Exports.result; wrapMode: Text.WrapAnywhere }

    buttons: [
        WButton { objectName: "exportCancel"; text: Exports.state === "done" ? qsTr("Close") : qsTr("Cancel"); onClicked: if (Exports.state === "busy") Exports.cancel(); else d.close() },
        WButton { objectName: "exportFolder"; visible: Exports.state === "done"; highlighted: true; iconName: "folder"; text: qsTr("Open folder"); onClicked: { Exports.showInFolder(); d.close() } },
        WButton {
            objectName: "exportStart"
            visible: d.ready
            enabled: Exports.possible
            highlighted: true
            text: qsTr("Export…")
            onClicked: d.files.saveFile(qsTr("Export"), Exports.filter(), Exports.suggestedFile(), Exports.format, u => Exports.start(u[0]))
        }
    ]
}
