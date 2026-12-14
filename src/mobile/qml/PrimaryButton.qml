import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

Button {
    id: control
    Material.foreground: Material.theme === Material.Dark ? "#08243a" : "white"
    icon.color: Material.foreground
    background: Rectangle {
        implicitHeight: 48
        radius: 8
        color: control.Material.theme === Material.Dark ? "#6ec4ff" : "#006eb3"
        opacity: !control.enabled ? 0.4 : control.down ? 0.8 : 1
    }
}
