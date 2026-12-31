import QtQuick
import QtQuick.Templates as T
import Whiteboard.Canvas
import Whiteboard.Ui
import ".."
import "../components"
import "../groups"
import "../live"

FocusScope {
    id: screen
    focus: true

    // The bars glide in once the board is there.
    property real there: App.loading ? 0 : 1
    Behavior on there { enabled: screen.there < 1; NumberAnimation { duration: Theme.slow; easing.type: Easing.OutCubic } }

    WhiteboardCanvas { id: canvas; objectName: "canvas"; anchors.fill: parent }
    Component.onCompleted: { forceActiveFocus(); App.attachCanvas(canvas) }
    Component.onDestruction: App.attachCanvas(null)

    // A press on the canvas ends typing in the title or a popup.
    Connections {
        target: Events
        function onPressed() { if (Events.canvasPressed && !Board.textActive && !Events.dialogOpen) screen.forceActiveFocus() }
    }
    Connections { target: Board; function onExportRequested() { exportDialog.open() } }

    DropArea {
        anchors.fill: parent
        enabled: Board.isOpen && !Board.readOnly
        onEntered: drag => drag.accepted = drag.hasUrls
        onDropped: drop => { if (drop.hasUrls) { Board.insertFilesAt(drop.urls, Qt.point(drop.x, drop.y)); drop.accept(Qt.CopyAction) } }
    }
    OptionalPart { objectName: "textOverlay"; address: "qrc:/wb/text/TextEditorOverlay.qml"; anchors.fill: parent }
    LockBadge { anchors.fill: parent }
    RemoteCursorsOverlay { anchors.fill: parent }

    FilePicker { id: files }
    SaveFailureBar {
        id: failure
        files: files
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 72 }
        width: Math.min(760, parent.width - 2 * Theme.margin)
    }

    // Live room reconnecting banner
    Panel {
        id: reconnectingBanner
        objectName: "liveReconnectingBanner"
        visible: Board.isLiveRoom && !Board.liveEnded && Board.liveStatus === "reconnecting"
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 72 }
        width: Math.min(420, parent.width - 2 * Theme.margin)
        height: 40
        Row {
            anchors.centerIn: parent
            spacing: 8
            Spinner { anchors.verticalCenter: parent.verticalCenter }
            WLabel { text: qsTr("Reconnecting to live room…"); anchors.verticalCenter: parent.verticalCenter }
        }
    }

    // Post-end grace banner: canvas becomes local read-only view so peers can Copy or Export before leaving
    Panel {
        id: endedBanner
        objectName: "liveEndedBanner"
        visible: Board.isLiveRoom && Board.liveEnded
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 72 }
        width: Math.min(760, parent.width - 2 * Theme.margin)
        height: 48
        Row {
            anchors { fill: parent; leftMargin: 14; rightMargin: 10 }
            spacing: 10
            Icon { name: "info"; size: 18; color: Theme.accent; anchors.verticalCenter: parent.verticalCenter }
            WLabel {
                width: parent.width - 28 - endedActions.width - 20
                text: qsTr("The host ended this live room — Copy to My Boards or Export before leaving.")
                elide: Text.ElideRight
                anchors.verticalCenter: parent.verticalCenter
            }
            Row {
                id: endedActions
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                WButton {
                    objectName: "endedBannerCopyBtn"
                    highlighted: true
                    height: 32
                    leftPadding: 10; rightPadding: 10
                    iconName: "copy"
                    busy: Board.liveCopying
                    enabled: !Board.liveCopying
                    text: qsTr("Copy to My Boards")
                    onClicked: Board.copyLiveRoomToLocal()
                }
                WButton {
                    objectName: "endedBannerExportBtn"
                    height: 32
                    leftPadding: 10; rightPadding: 10
                    iconName: "export"
                    text: qsTr("Export")
                    onClicked: exportDialog.open()
                }
            }
        }
    }
    SelectionBar {
        objectName: "selectionBar"
        topLimit: failure.visible ? failure.y + failure.height + 8 : 68
        bottomLimit: zoom.raised ? 128 : 76
    }
    TitleBar {
        id: title
        objectName: "titleBar"
        opacity: screen.there
        transform: Translate { y: (screen.there - 1) * 24 }
        anchors { left: parent.left; top: parent.top; margins: Theme.margin }
        available: Math.min((Board.isCloudPreview || Board.isLiveRoom) ? 820 : 640, parent.width - actions.width - 3 * Theme.margin)
        onShareRequested: { Board.finishText(); shareDialog.openForBoard(Board.boardId, Board.title) }
        onGoLiveRequested: { Board.finishText(); liveRoomDialog.openCreateFromBoard(Board.boardId, Board.title) }
        onUpdateSharedRequested: {
            Board.finishText()                    // may be the only change
            if (!Board.hasUnpushedChanges) return
            if (Board.shareLinks.length === 1) {
                Cloud.updateSharedBoards(Board.boardId, [Board.shareLinks[0].groupId])
            } else if (Board.shareLinks.length > 1) {
                updateSharedDialog.openForBoard(Board.boardId, Board.shareLinks)
            }
        }
    }
    ActionBar {
        id: actions
        objectName: "actionBar"
        opacity: screen.there
        transform: Translate { y: (screen.there - 1) * 24 }
        anchors { right: parent.right; top: parent.top; margins: Theme.margin }
        onExportWanted: exportDialog.open()
    }
    Toolbar {
        id: toolbar
        objectName: "toolbar"
        opacity: screen.there
        transform: Translate { y: (1 - screen.there) * 36 }
        visible: Board.isOpen && !Board.readOnly
        files: files
        available: parent.width - 2 * Theme.margin
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: Theme.margin }
    }
    ZoomBar {
        id: zoom
        objectName: "zoomBar"
        opacity: screen.there
        transform: Translate { y: (1 - screen.there) * 36 }
        // Above the toolbar when there is no room beside it.
        readonly property bool raised: toolbar.visible && (parent.width - toolbar.width) / 2 < width + 2 * Theme.margin
        anchors { right: parent.right; bottom: parent.bottom; rightMargin: Theme.margin; bottomMargin: raised ? Theme.margin * 2 + 56 : Theme.margin + 6 }
    }
    Rectangle {
        id: loading
        objectName: "loading"
        property bool blocksCanvas: true
        anchors.fill: parent
        visible: App.loading
        color: Theme.page
        opacity: 0
        WLabel { anchors.centerIn: parent; text: qsTr("Opening the board…"); font.pixelSize: Theme.titleFont }
        // Runs on the render thread, so it also works while the board is being read. The curve stays near
        // zero for the first 150 ms, so quick openings show nothing.
        OpacityAnimator { target: loading; running: App.loading; from: 0; to: 1; duration: 300; easing.type: Easing.InExpo }
    }
    ExportDialog { id: exportDialog; files: files }
    ShareBoardDialog { id: shareDialog }
    UpdateSharedDialog { id: updateSharedDialog }
    LiveRoomDialog { id: liveRoomDialog }
    OptionalPart {
        id: pdf
        objectName: "pdfDialog"
        address: "qrc:/wb/content/PdfImportDialog.qml"
        anchors.fill: parent
        active: false
    }
    Connections {
        target: Board
        function onPdfNeedsChoice(path, pages, needsPassword) {
            if (!pdf.present) { Board.importWholePdf(path, pages); return }
            pdf.active = true
            if ("still" in pdf.item) pdf.item.still = App.reducedMotion
            pdf.item.ask(path, pages, needsPassword)
        }
    }
}
