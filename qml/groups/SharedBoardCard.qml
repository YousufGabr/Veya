import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import ".."
import "../components"

// Card representing a shared board inside GroupDetailScreen.
T.AbstractButton {
    id: card
    required property int index
    required property string boardId
    required property string groupId
    required property string ownerId
    required property string ownerName
    required property string title
    required property string thumbnailUrl
    required property int version
    required property int likeCount
    required property bool likedByMe
    required property string updatedAt

    signal menuRequested(Item from)
    signal likersRequested(Item from)
    signal copyRequested()
    readonly property string transfer: Cloud.transferBoardId === boardId ? Cloud.transferKind : ""   // of this board

    objectName: "sharedBoardCard"
    hoverEnabled: true
    focusPolicy: Qt.NoFocus
    Accessible.role: Accessible.ListItem
    Accessible.name: qsTr("%1 by %2, %3 likes").arg(title).arg(ownerName).arg(likeCount)
    onClicked: Cloud.openPreview(groupId, boardId)

    TapHandler { acceptedButtons: Qt.RightButton; onTapped: card.menuRequested(dots) }

    background: Rectangle {
        radius: Theme.radius
        color: Theme.surface
        border { width: 1; color: card.hovered ? Theme.accent : Theme.line }
        Behavior on border.color { ColorAnimation { duration: Theme.fast } }
    }

    contentItem: Item {
        Item {
            id: thumb
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 8 }
            height: parent.height - 102
            Rectangle { anchors.fill: parent; radius: Theme.smallRadius; color: Theme.page }
            Icon {
                anchors.centerIn: parent
                visible: image.status !== Image.Ready && image.status !== Image.Loading
                name: "board"
                size: 40
                color: Theme.faint
            }
            Image {
                id: image
                anchors.fill: parent
                source: card.thumbnailUrl
                asynchronous: true
                fillMode: Image.PreserveAspectFit
                smooth: true
                mipmap: true
            }
            Spinner {
                anchors.centerIn: parent
                size: 28
                visible: image.status === Image.Loading && card.transfer !== "preview"
            }
            Rectangle {
                objectName: "previewLoading"
                anchors.fill: parent
                radius: Theme.smallRadius
                visible: card.transfer === "preview"
                color: Theme.shade
                Rectangle {
                    anchors.centerIn: parent
                    width: 44; height: 44; radius: 22
                    color: Theme.surface
                    Spinner { anchors.centerIn: parent; size: 24 }
                }
            }
            Rectangle {
                anchors { right: parent.right; top: parent.top; margins: 6 }
                width: verText.implicitWidth + 12
                height: 20
                radius: 10
                color: Theme.surface
                border { width: 1; color: Theme.line }
                Text {
                    id: verText
                    anchors.centerIn: parent
                    text: "v" + card.version
                    color: Theme.subtle
                    font { pixelSize: 11; weight: Font.DemiBold }
                    textFormat: Text.PlainText
                }
            }
        }

        Text {
            id: titleText
            anchors { left: parent.left; right: dots.left; top: thumb.bottom; leftMargin: 12; topMargin: 8; rightMargin: 4 }
            text: card.title
            color: Theme.text
            font { pixelSize: Theme.fontSize; weight: Font.DemiBold }
            elide: Text.ElideRight
            textFormat: Text.PlainText
        }

        WIconButton {
            id: dots
            objectName: "sharedCardMenu-" + card.index
            width: 30; height: 30
            anchors { right: parent.right; top: thumb.bottom; rightMargin: 8; topMargin: 4 }
            iconName: "more"
            hint: qsTr("More options")
            focusPolicy: Qt.NoFocus
            onClicked: card.menuRequested(dots)
        }

        Row {
            id: ownerRow
            anchors { left: parent.left; right: parent.right; top: titleText.bottom; leftMargin: 12; rightMargin: 12; topMargin: 4 }
            spacing: 6
            Rectangle {
                width: 18; height: 18; radius: 9
                color: Theme.accentSoft
                anchors.verticalCenter: parent.verticalCenter
                Text {
                    anchors.centerIn: parent
                    text: Cloud.initials(card.ownerName || "?")
                    color: Theme.accent
                    font { pixelSize: 9; weight: Font.DemiBold }
                    textFormat: Text.PlainText
                }
            }
            Text {
                width: parent.width - 24
                text: card.updatedAt ? (card.ownerName + " · " + card.updatedAt) : card.ownerName
                color: Theme.subtle
                font.pixelSize: Theme.smallFont
                elide: Text.ElideRight
                textFormat: Text.PlainText
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        Item {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 8; rightMargin: 8; bottomMargin: 6 }
            height: 32

            Row {
                anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                spacing: 2
                WIconButton {
                    objectName: "likeBtn-" + card.index
                    width: 32; height: 32
                    iconName: card.likedByMe ? "heart-filled" : "heart"
                    iconColor: card.likedByMe ? Theme.danger : Theme.subtle
                    hint: card.likedByMe ? qsTr("Unlike") : qsTr("Like")
                    focusPolicy: Qt.NoFocus
                    onClicked: Cloud.toggleLike(card.groupId, card.boardId)
                }
                T.AbstractButton {
                    id: countBtn
                    objectName: "likeCountBtn-" + card.index
                    implicitWidth: Math.max(24, countLabel.implicitWidth + 10)
                    height: 30
                    anchors.verticalCenter: parent.verticalCenter
                    hoverEnabled: true
                    focusPolicy: Qt.NoFocus
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("%1 likes. Show who liked").arg(card.likeCount)
                    onClicked: card.likersRequested(countBtn)
                    background: Rectangle {
                        radius: 6
                        color: countBtn.down ? Theme.pressed : countBtn.hovered ? Theme.hover : "transparent"
                    }
                    contentItem: Text {
                        id: countLabel
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        text: String(card.likeCount)
                        color: card.likedByMe ? Theme.danger : Theme.subtle
                        font { pixelSize: Theme.smallFont; weight: Font.DemiBold }
                        textFormat: Text.PlainText
                    }
                }
            }

            WButton {
                objectName: "copyCardBtn-" + card.index
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                height: 30
                leftPadding: 8; rightPadding: 10
                iconName: "copy"
                busy: card.transfer === "copy"
                enabled: !Cloud.transferActive
                text: busy ? qsTr("Copying…") : qsTr("Copy")
                hint: qsTr("Copy to My Boards")
                focusPolicy: Qt.NoFocus
                onClicked: card.copyRequested()
            }
        }
    }
}
