import QtQuick
import QtQuick.Templates as T
import Whiteboard.Ui
import ".."
import "../components"
import "../groups"

// Top left: back, title, save state (+ share/update for local boards; preview/like/copy for cloud previews).
Panel {
    id: bar
    property real available: 400
    property bool editing: false
    signal shareRequested()
    signal updateSharedRequested()
    signal goLiveRequested()

    readonly property bool preview: Board.isCloudPreview
    readonly property bool live: Board.isLiveRoom
    readonly property bool hasLinks: !preview && !live && Cloud.signedIn && Board.shareLinks.length > 0
    readonly property bool showLocalShare: !preview && !live && Cloud.signedIn
    // There is one transfer at a time. "busy" is shown only by the button that belongs to it.
    readonly property bool updating: Cloud.transferKind === "update" && Cloud.transferBoardId === Board.boardId
    readonly property bool sharing: Cloud.transferKind === "share" && Cloud.transferBoardId === Board.boardId

    width: Math.min(bar.available, row.width + 12); height: 48
    function edit() { if (Board.readOnly) return; editing = true; field.text = Board.title; field.forceActiveFocus(); field.selectAll() }
    function finish(keep) { if (!editing) return; editing = false; if (keep) Board.rename(field.text) }

    Row {
        id: row
        x: 4; height: parent.height
        spacing: 4

        WIconButton {
            id: backBtn
            objectName: "back"
            iconName: "back"
            hint: bar.preview ? qsTr("Back to group") : qsTr("All boards")
            anchors.verticalCenter: parent.verticalCenter
            onClicked: { bar.finish(true); App.showHome() }
        }

        // Local or live board title (editable when not read-only)
        WMenuRow {
            id: title
            objectName: "title"
            visible: !bar.preview && !bar.editing
            readonly property real reserved: backBtn.width
                + (saveStateRow.visible ? saveStateRow.width : 0)
                + (localShareRow.visible ? localShareRow.width : 0)
                + (liveRow.visible ? liveRow.width : 0) + 32
            width: Math.max(72, Math.min(measure.implicitWidth + 24, bar.available - reserved))
            height: 36
            anchors.verticalCenter: parent.verticalCenter
            enabled: !Board.readOnly
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Rename the board: %1").arg(Board.title)
            onClicked: bar.edit()
            Text { id: measure; visible: false; text: Board.title; font { pixelSize: 15; weight: Font.DemiBold } }
            Text {
                anchors { fill: parent; leftMargin: 12; rightMargin: 12 }
                text: Board.title; font: measure.font; color: Theme.text
                elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter; textFormat: Text.PlainText
            }
        }
        WTextField {
            id: field
            objectName: "titleField"
            visible: !bar.preview && bar.editing
            width: Math.max(100, Math.min(240, bar.available - backBtn.width - (saveStateRow.visible ? saveStateRow.width : 0) - (localShareRow.visible ? localShareRow.width : 0) - (liveRow.visible ? liveRow.width : 0) - 32))
            anchors.verticalCenter: parent.verticalCenter
            name: qsTr("Title")
            maximumLength: 120
            onAccepted: bar.finish(true)
            onActiveFocusChanged: if (!activeFocus) bar.finish(true)
            Keys.onEscapePressed: bar.finish(false)
        }

        // Local board save state
        Row {
            id: saveStateRow
            objectName: "saveState"
            visible: !bar.preview && !bar.live
            anchors.verticalCenter: parent.verticalCenter
            leftPadding: 4; rightPadding: 6
            spacing: 5
            Icon {
                size: 15
                name: Board.readOnly ? "info" : Board.saveState === "saved" ? "check" : Board.saveState === "failing" ? "warning" : "more"
                color: Board.saveState === "failing" ? Theme.danger : Theme.subtle
                anchors.verticalCenter: parent.verticalCenter
            }
            WLabel {
                subtle: true
                width: Math.max(implicitWidth, 48)
                color: Board.saveState === "failing" ? Theme.danger : Theme.subtle
                text: Board.readOnly ? qsTr("View only") : Board.saveState === "saved" ? qsTr("Saved") : Board.saveState === "failing" ? qsTr("Not saved") : qsTr("Saving…")
            }
        }

        // Local board share / update controls (only when signed in)
        Row {
            id: localShareRow
            visible: bar.showLocalShare
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4

            Rectangle { width: 1; height: 22; color: Theme.line; anchors.verticalCenter: parent.verticalCenter }

            // Update shared button when already linked to 1+ groups
            Item {
                visible: bar.hasLinks
                width: updateBtn.implicitWidth
                height: 34
                anchors.verticalCenter: parent.verticalCenter
                WButton {
                    id: updateBtn
                    objectName: "updateSharedBtn"
                    height: 34
                    leftPadding: 10; rightPadding: 12
                    iconName: "upload"
                    busy: bar.updating
                    // Text still being typed counts as something new.
                    enabled: !Cloud.transferActive && (Board.hasUnpushedChanges || Board.textActive)
                    text: bar.updating ? qsTr("Updating…") : bar.available < 480 ? qsTr("Update") : qsTr("Update shared")
                    hint: bar.updating ? "" : enabled ? qsTr("Local changes ready to push") : qsTr("The shared version is up to date")
                    onClicked: bar.updateSharedRequested()
                }
                Rectangle {
                    objectName: "unpushedDot"
                    visible: Board.hasUnpushedChanges && !bar.updating
                    width: 8; height: 8; radius: 4
                    color: Theme.accent
                    anchors { right: updateBtn.right; top: updateBtn.top; margins: -2 }
                }
            }

            // Share button (full text when not yet linked & wide enough, icon-only otherwise)
            WButton {
                objectName: "shareBoardBtn"
                visible: !bar.hasLinks && bar.available >= 440
                height: 34
                leftPadding: 10; rightPadding: 12
                iconName: "share"
                busy: bar.sharing
                enabled: !Cloud.transferActive
                text: bar.sharing ? qsTr("Sharing…") : qsTr("Share")
                hint: qsTr("Share to a group")
                anchors.verticalCenter: parent.verticalCenter
                onClicked: bar.shareRequested()
            }
            WIconButton {
                objectName: "shareBoardIconBtn"
                visible: bar.hasLinks || bar.available < 440
                width: 34; height: 34
                iconName: "share"
                busy: bar.sharing
                enabled: !Cloud.transferActive
                hint: bar.hasLinks ? qsTr("Share to another group") : qsTr("Share to a group")
                anchors.verticalCenter: parent.verticalCenter
                onClicked: bar.shareRequested()
            }

            WIconButton {
                objectName: "goLiveBtn"
                visible: Cloud.configured && Cloud.signedIn
                width: 34; height: 34
                iconName: "users"
                enabled: !Cloud.liveBusy
                hint: qsTr("Go Live — start a real-time room from this board")
                anchors.verticalCenter: parent.verticalCenter
                onClicked: bar.goLiveRequested()
            }
        }

        // Live room controls: Room Code pill, Peer Stack / Host Menu, Copy to My Boards
        Row {
            id: liveRow
            visible: bar.live
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6

            Rectangle { width: 1; height: 22; color: Theme.line; anchors.verticalCenter: parent.verticalCenter }

            CollabBar {
                anchors.verticalCenter: parent.verticalCenter
            }

            WButton {
                objectName: "liveCopyToLocalBtn"
                highlighted: Board.liveEnded
                height: 32
                leftPadding: 10; rightPadding: 12
                iconName: "copy"
                busy: Board.liveCopying
                enabled: !Board.liveCopying
                text: Board.liveCopying ? qsTr("Copying…") : bar.available < 620 ? qsTr("Copy") : qsTr("Copy to My Boards")
                hint: qsTr("Save an independent copy to My Boards")
                anchors.verticalCenter: parent.verticalCenter
                onClicked: Board.copyLiveRoomToLocal()
            }
        }

        // Cloud preview mode: Title, Author + Preview tag, Like + Count, Copy to My Boards
        Item {
            id: previewTitleBox
            visible: bar.preview
            readonly property real reserved: backBtn.width + previewBadge.width + previewActions.width + 36
            width: Math.max(72, Math.min(previewTitleMeasure.implicitWidth + 16, bar.available - reserved))
            height: 36
            anchors.verticalCenter: parent.verticalCenter

            Text { id: previewTitleMeasure; visible: false; text: Board.title; font { pixelSize: 15; weight: Font.DemiBold } }
            Text {
                anchors { fill: parent; leftMargin: 6; rightMargin: 6 }
                text: Board.title
                font: previewTitleMeasure.font
                color: Theme.text
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
                textFormat: Text.PlainText
            }
        }

        Row {
            id: previewBadge
            objectName: "previewBadge"
            visible: bar.preview
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6

            Rectangle {
                width: previewTagText.implicitWidth + 12
                height: 22
                radius: 11
                color: Theme.accentSoft
                anchors.verticalCenter: parent.verticalCenter
                Text {
                    id: previewTagText
                    anchors.centerIn: parent
                    text: qsTr("Preview")
                    color: Theme.accent
                    font { pixelSize: 11; weight: Font.DemiBold }
                    textFormat: Text.PlainText
                }
            }

            Text {
                visible: bar.available >= 560 && Boolean(Board.previewBoard.ownerName)
                width: Math.min(implicitWidth, 120)
                text: qsTr("by %1").arg(Board.previewBoard.ownerName || "")
                color: Theme.subtle
                font.pixelSize: Theme.smallFont
                elide: Text.ElideRight
                textFormat: Text.PlainText
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        Row {
            id: previewActions
            visible: bar.preview
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4

            Rectangle { width: 1; height: 22; color: Theme.line; anchors.verticalCenter: parent.verticalCenter }

            WIconButton {
                objectName: "previewLikeBtn"
                width: 34; height: 34
                anchors.verticalCenter: parent.verticalCenter
                iconName: Board.previewBoard.likedByMe ? "heart-filled" : "heart"
                iconColor: Board.previewBoard.likedByMe ? Theme.danger : Theme.subtle
                hint: Board.previewBoard.likedByMe ? qsTr("Unlike") : qsTr("Like")
                onClicked: Cloud.toggleLike(Board.previewBoard.groupId || "", Board.previewBoard.id || "")
            }

            T.AbstractButton {
                id: previewLikeCountBtn
                objectName: "previewLikeCountBtn"
                implicitWidth: Math.max(26, previewLikeCountText.implicitWidth + 10)
                height: 32
                anchors.verticalCenter: parent.verticalCenter
                hoverEnabled: true
                focusPolicy: Qt.TabFocus
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("%1 likes. Show who liked").arg(Board.previewBoard.likeCount ?? 0)
                onClicked: {
                    Cloud.loadLikers(Board.previewBoard.groupId || "", Board.previewBoard.id || "")
                    previewLikers.toggle(previewLikeCountBtn)
                }
                background: Rectangle {
                    radius: height / 2
                    color: previewLikeCountBtn.down ? Theme.pressed : previewLikeCountBtn.hovered ? Theme.hover : "transparent"
                    FocusRing { visible: previewLikeCountBtn.visualFocus }
                }
                contentItem: Text {
                    id: previewLikeCountText
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    text: String(Board.previewBoard.likeCount ?? 0)
                    color: Board.previewBoard.likedByMe ? Theme.danger : Theme.subtle
                    font { pixelSize: Theme.smallFont; weight: Font.DemiBold }
                    textFormat: Text.PlainText
                }
            }

            WButton {
                objectName: "copyToLocalBtn"
                highlighted: true
                height: 34
                leftPadding: 10; rightPadding: 12
                iconName: "copy"
                busy: Cloud.transferKind === "copy"
                enabled: !Cloud.transferActive
                text: busy ? qsTr("Copying…") : bar.available < 520 ? qsTr("Copy") : qsTr("Copy to My Boards")
                hint: qsTr("Save an editable copy to My Boards")
                anchors.verticalCenter: parent.verticalCenter
                onClicked: Cloud.copyPreviewToLocal()
            }
        }
    }

    LikersPopup {
        id: previewLikers
        above: false
        exclusive: false
    }
}
