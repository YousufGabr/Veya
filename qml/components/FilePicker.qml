import QtQuick

// Windows' own file dialogs. The callbacks get a list of addresses.
Loader {
    objectName: "files"
    source: ""
    // A plain name would be looked for beside the file that uses this component.
    function ready() { if (!item) source = Qt.resolvedUrl("FileDialogs.qml"); return item }
    function openFiles(title, filters, callback) { ready().openFiles(title, filters, callback) }
    function saveFile(title, filter, suggestion, suffix, callback) { ready().saveFile(title, filter, suggestion, suffix, callback) }
    function chooseFolder(title, callback) { ready().chooseFolder(title, callback) }
}
