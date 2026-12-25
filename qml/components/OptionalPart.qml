import QtQuick
import Whiteboard.Ui

// A part made by another module. Stays empty if that module is not there.
Loader {
    property string address
    readonly property bool present: App.exists(address)
    source: present ? address : ""
}
