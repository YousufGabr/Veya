import QtQuick
import "../components"

// Solid, dashed or dotted. The values are those of LineStyle.
WSegments {
    name: qsTr("Line style")
    options: [{ value: 0, hint: qsTr("Solid"), icon: "line-solid" }, { value: 1, hint: qsTr("Dashed"), icon: "line-dashed" },
              { value: 2, hint: qsTr("Dotted"), icon: "line-dotted" }]
}
