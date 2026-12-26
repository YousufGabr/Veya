import QtQuick
import ".."

// "Loading…" with a turning circle, for a list that is still empty.
Row {
    id: root
    property string text: qsTr("Loading…")
    spacing: 8
    Spinner { anchors.verticalCenter: parent.verticalCenter }
    WLabel { subtle: true; text: root.text; anchors.verticalCenter: parent.verticalCenter }
}
