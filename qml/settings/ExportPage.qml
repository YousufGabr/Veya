import QtQuick
import Whiteboard.Ui
import ".."
import "../components"

Column {
    PageTitle { text: qsTr("Export") }
    SettingRow {
        title: qsTr("Include the background pattern")
        detail: qsTr("Dots, grid or lines in exported files. The background color is always included.")
        WSwitch { objectName: "exportPattern"; name: qsTr("Include the background pattern"); checked: Prefs.exportPattern; onToggled: { Prefs.exportPattern = checked; checked = Qt.binding(() => Prefs.exportPattern) } }
    }
}
