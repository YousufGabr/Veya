import QtQuick
import QtQuick.Templates as T
import Whiteboard.Canvas
import Whiteboard.Ui
import ".."
import "../components"
import "../groups"

FocusScope {
    id: screen
    focus: true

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

    FilePicker { id: files }
    SaveFailureBar {
        id: failure
        files: files
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 72 }
        width: Math.min(760, parent.width - 2 * Theme.margin)
    }
    SelectionBar {
        objectName: "selectionBar"
        topLimit: failure.visible ? failure.y + failure.height + 8 : 68
        bottomLimit: zoom.raised ? 128 : 76
    }
    TitleBar {
        id: title
        objectName: "titleBar"
        anchors { left: parent.left; top: parent.top; margins: Theme.margin }
        available: Math.min(Board.isCloudPreview ? 780 : 640, parent.width - actions.width - 3 * Theme.margin)
        onShareRequested: { Board.finishText(); shareDialog.openForBoard(Board.boardId, Board.title) }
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
        anchors { right: parent.right; top: parent.top; margins: Theme.margin }
        onExportWanted: exportDialog.open()
    }
    Toolbar {
        id: toolbar
        objectName: "toolbar"
        visible: Board.isOpen && !Board.readOnly
        files: files
        available: parent.width - 2 * Theme.margin
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: Theme.margin }
    }
    ZoomBar {
        id: zoom
        objectName: "zoomBar"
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
            pdf.item.ask(path, pages, needsPassword)
        }
    }
}
