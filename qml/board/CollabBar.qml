import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import ".."
import "../components"

// Compact live room controls inside TitleBar: clickable room code pill, peer stack, and host popover.
Row {
    id: collab
    objectName: "collabBar"
    spacing: 6
    height: 36

    // Clickable room code pill + live connection status dot
    T.Button {
        id: codePill
        objectName: "liveCodePill"
        height: 32
        implicitWidth: codeRow.implicitWidth + 18
        anchors.verticalCenter: parent.verticalCenter
        hoverEnabled: true
        focusPolicy: Qt.TabFocus
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Copy live room code %1").arg(Board.liveRoomCode)
        onClicked: Cloud.copyToClipboard(Board.liveRoomCode)

        background: Rectangle {
            radius: 16
            color: codePill.down ? Theme.pressed : codePill.hovered ? Theme.hover : Theme.surface
            border { width: 1; color: Theme.line }
            FocusRing { visible: codePill.visualFocus; radius: 16 }
        }
        contentItem: Row {
            id: codeRow
            anchors.centerIn: parent
            spacing: 6
            Rectangle {
                width: 8; height: 8; radius: 4
                anchors.verticalCenter: parent.verticalCenter
                color: Board.liveEnded ? Theme.danger
                     : Board.liveStatus === "connected" ? "#16a34a"
                     : "#d97706"
            }
            Text {
                text: Board.liveRoomCode
                color: Theme.text
                font { pixelSize: Theme.smallFont; weight: Font.DemiBold; family: "Consolas" }
                textFormat: Text.PlainText
                anchors.verticalCenter: parent.verticalCenter
            }
            Icon {
                name: "copy"
                size: 13
                color: Theme.subtle
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        WTip { visible: codePill.hovered; text: qsTr("Click to copy room code") }
    }

    // Peer avatars + menu button
    T.Button {
        id: peersBtn
        objectName: "livePeersBtn"
        height: 32
        implicitWidth: peersRow.implicitWidth + 14
        anchors.verticalCenter: parent.verticalCenter
        hoverEnabled: true
        focusPolicy: Qt.TabFocus
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Participants (%1)").arg(Board.livePeers.length)
        onClicked: peersPopup.toggle(peersBtn)

        background: Rectangle {
            radius: 16
            color: peersBtn.down ? Theme.pressed : peersBtn.hovered ? Theme.hover : Theme.surface
            border { width: 1; color: Theme.line }
            FocusRing { visible: peersBtn.visualFocus; radius: 16 }
        }
        contentItem: Row {
            id: peersRow
            anchors.centerIn: parent
            spacing: 4

            Row {
                spacing: -6
                anchors.verticalCenter: parent.verticalCenter
                Repeater {
                    model: Math.min(4, Board.livePeers.length)
                    delegate: Rectangle {
                        required property int index
                        readonly property var peer: Board.livePeers[index]
                        width: 22; height: 22; radius: 11
                        color: peer ? peer.color : Theme.accent
                        border { width: 1.5; color: Theme.surface }
                        Text {
                            anchors.centerIn: parent
                            text: peer ? Cloud.initials(peer.displayName) : "?"
                            color: "#ffffff"
                            font { pixelSize: 9; weight: Font.Bold }
                            textFormat: Text.PlainText
                        }
                    }
                }
            }

            Text {
                visible: Board.livePeers.length > 4
                text: "+" + (Board.livePeers.length - 4)
                color: Theme.subtle
                font { pixelSize: 11; weight: Font.DemiBold }
                textFormat: Text.PlainText
                anchors.verticalCenter: parent.verticalCenter
            }

            Icon {
                name: "chevron-down"
                size: 13
                color: Theme.subtle
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        WTip { visible: peersBtn.hovered; text: qsTr("Participants & room controls") }
    }

    WPopup {
        id: peersPopup
        objectName: "livePeersPopup"
        above: false
        name: qsTr("Live Room")

        Column {
            width: 268
            spacing: 8

            Row {
                width: parent.width
                spacing: 6
                WLabel {
                    text: qsTr("Participants (%1)").arg(Board.livePeers.length)
                    font.weight: Font.DemiBold
                    anchors.verticalCenter: parent.verticalCenter
                }
                Rectangle {
                    visible: Board.liveReadOnly
                    width: roTag.implicitWidth + 10; height: 20; radius: 10
                    color: Theme.accentSoft
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        id: roTag
                        anchors.centerIn: parent
                        text: qsTr("View only")
                        color: Theme.accent
                        font { pixelSize: 10; weight: Font.DemiBold }
                        textFormat: Text.PlainText
                    }
                }
            }

            Column {
                width: parent.width
                spacing: 4
                Repeater {
                    model: Board.livePeers
                    delegate: Item {
                        required property var modelData
                        width: parent.width
                        height: 34

                        Row {
                            anchors { fill: parent; leftMargin: 4; rightMargin: 4 }
                            spacing: 8

                            Rectangle {
                                width: 24; height: 24; radius: 12
                                color: modelData.color
                                anchors.verticalCenter: parent.verticalCenter
                                Text {
                                    anchors.centerIn: parent
                                    text: Cloud.initials(modelData.displayName)
                                    color: "#ffffff"
                                    font { pixelSize: 10; weight: Font.Bold }
                                    textFormat: Text.PlainText
                                }
                            }

                            WMenuRow {
                                width: parent.width - 32 - (kickBtn.visible ? kickBtn.width + 8 : 0)
                                height: 32
                                anchors.verticalCenter: parent.verticalCenter
                                enabled: !modelData.isMe
                                onClicked: {
                                    Board.jumpToPeer(modelData.userId)
                                    peersPopup.close()
                                }
                                Text {
                                    anchors { fill: parent; leftMargin: 4; rightMargin: 4 }
                                    text: modelData.displayName
                                          + (modelData.isHost ? qsTr(" (Host)") : "")
                                          + (modelData.isMe ? qsTr(" (You)") : "")
                                    color: Theme.text
                                    font.pixelSize: Theme.fontSize
                                    elide: Text.ElideRight
                                    verticalAlignment: Text.AlignVCenter
                                    textFormat: Text.PlainText
                                }
                            }

                            WIconButton {
                                id: kickBtn
                                objectName: "kickPeerBtn_" + modelData.userId
                                visible: Board.isLiveHost && !modelData.isMe && !Board.liveEnded
                                width: 28; height: 28
                                anchors.verticalCenter: parent.verticalCenter
                                iconName: "close"
                                iconColor: Theme.danger
                                hint: qsTr("Kick & ban from room")
                                onClicked: Board.kickLivePeer(modelData.userId)
                            }
                        }
                    }
                }
            }

            // Host controls
            Column {
                visible: Board.isLiveHost && !Board.liveEnded
                width: parent.width
                spacing: 10

                Rectangle { width: parent.width; height: 1; color: Theme.line }

                Item {
                    width: parent.width; height: 28
                    WLabel {
                        anchors { left: parent.left; right: hostRoSwitch.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        text: qsTr("View-only mode")
                    }
                    WSwitch {
                        id: hostRoSwitch
                        objectName: "hostReadOnlySwitch"
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        name: qsTr("View-only mode")
                        checked: Board.liveReadOnly
                        onToggled: Board.setLiveReadOnly(checked)
                    }
                }

                Item {
                    width: parent.width; height: 28
                    WLabel {
                        anchors { left: parent.left; right: hostLockSwitch.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        text: qsTr("Lock room")
                    }
                    WSwitch {
                        id: hostLockSwitch
                        objectName: "hostLockRoomSwitch"
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        name: qsTr("Lock room")
                        checked: Board.liveLocked
                        onToggled: Board.setLiveLocked(checked)
                    }
                }

                WButton {
                    objectName: "endLiveRoomBtn"
                    width: parent.width
                    danger: true
                    text: qsTr("End Live Room")
                    onClicked: {
                        peersPopup.close()
                        Board.endLiveRoom()
                    }
                }
            }
        }
    }
}
