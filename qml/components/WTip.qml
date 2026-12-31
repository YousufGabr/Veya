import QtQuick
import QtQuick.Templates as T
import ".."

T.ToolTip {
    id: tip
    property Item target: parent as Item
    x: target ? Math.round((target.width - width) / 2) : 0
    y: -height - 8
    margins: 6; padding: 7; leftPadding: 10; rightPadding: 10
    implicitWidth: label.implicitWidth + leftPadding + rightPadding
    implicitHeight: label.implicitHeight + topPadding + bottomPadding
    delay: 600
    closePolicy: T.Popup.NoAutoClose
    contentItem: Text { id: label; text: tip.text; color: "white"; font.pixelSize: Theme.smallFont; textFormat: Text.PlainText }
    background: Rectangle { color: Theme.tip; radius: 10 }
    enter: Transition { ParallelAnimation {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
        NumberAnimation { property: "scale"; from: 0.94; to: 1; duration: Theme.fast; easing.type: Easing.OutCubic }
    } }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.fast } }
}
