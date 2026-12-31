import QtQuick
import ".."

// The gradient of the logo, for fills.
Gradient {
    orientation: Gradient.Horizontal
    GradientStop { position: 0; color: Theme.flowStart }
    GradientStop { position: 1; color: Theme.flowEnd }
}
