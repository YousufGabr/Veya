import QtQuick
import QtQuick.Dialogs

// Loaded only when first needed, by FilePicker.
Item {
    id: root
    property var done: null
    FileDialog { id: file; onAccepted: root.done(file.fileMode === FileDialog.OpenFiles ? file.selectedFiles : [file.selectedFile]) }
    FolderDialog { id: folder; onAccepted: root.done([folder.selectedFolder]) }
    function openFiles(title, filters, callback) {
        done = callback
        file.fileMode = FileDialog.OpenFiles
        file.title = title; file.nameFilters = filters
        file.open()
    }
    function saveFile(title, filter, suggestion, suffix, callback) {
        done = callback
        file.fileMode = FileDialog.SaveFile
        file.title = title; file.nameFilters = [filter]; file.defaultSuffix = suffix
        file.selectedFile = suggestion
        file.open()
    }
    function chooseFolder(title, callback) {
        done = callback
        folder.title = title
        folder.open()
    }
}
