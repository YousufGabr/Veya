import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import ".."
import "../components"

// Popup listing everyone who liked a shared board.
WPopup {
    id: popup
    objectName: "likersPopup"
    exclusive: true
    name: qsTr("Liked by")
    padding: 12
    contentWidth: 260
    contentHeight: contentCol.implicitHeight

    Column {
        id: contentCol
        width: popup.contentWidth
        spacing: 10

        Row {
            width: parent.width
            spacing: 6
            Icon { name: "heart-filled"; size: 16; color: Theme.danger; anchors.verticalCenter: parent.verticalCenter }
            Text {
                text: qsTr("Liked by")
                color: Theme.text
                font { pixelSize: Theme.fontSize; weight: Font.DemiBold }
                textFormat: Text.PlainText
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                visible: !Cloud.likersLoading && Cloud.likers.length > 0
                text: "(" + Cloud.likers.length + ")"
                color: Theme.subtle
                font.pixelSize: Theme.smallFont
                textFormat: Text.PlainText
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        WLabel {
            visible: Cloud.likersLoading
            width: parent.width
            subtle: true
            text: qsTr("Loading…")
        }

        WLabel {
            objectName: "likersEmpty"
            visible: !Cloud.likersLoading && Cloud.likers.length === 0
            width: parent.width
            subtle: true
            text: qsTr("No likes yet.")
        }

        ListView {
            id: list
            objectName: "likersList"
            visible: !Cloud.likersLoading && Cloud.likers.length > 0
            width: parent.width
            height: Math.min(contentHeight, 240)
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            spacing: 6
            model: Cloud.likers
            delegate: Row {
                required property var modelData
                width: list.width
                height: 36
                spacing: 10

                Rectangle {
                    width: 28; height: 28; radius: 14
                    color: Theme.accentSoft
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        anchors.centerIn: parent
                        text: Cloud.initials(modelData.displayName || "?")
                        color: Theme.accent
                        font { pixelSize: 11; weight: Font.DemiBold }
                        textFormat: Text.PlainText
                    }
                }
                Column {
                    width: parent.width - 38
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        width: parent.width
                        text: modelData.displayName || qsTr("Member")
                        color: Theme.text
                        font.pixelSize: Theme.fontSize
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                    }
                    Text {
                        visible: Boolean(modelData.likedAtText)
                        width: parent.width
                        text: modelData.likedAtText || ""
                        color: Theme.subtle
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                    }
                }
            }
            WScrollBar {
                orientation: Qt.Vertical
                parent: list
                anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
                size: list.visibleArea.heightRatio
                position: list.visibleArea.yPosition
                onPositionChanged: if (pressed) list.contentY = position * list.contentHeight
            }
        }
    }
}
