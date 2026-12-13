import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: control
    default property alias bodyData: body.data
    // Keep centered dialogs clear of system bars, including a cutout on either side.
    readonly property real safeWidth: parent.width - 2 * Math.max(parent.SafeArea.margins.left, parent.SafeArea.margins.right)
    readonly property real safeHeight: parent.height - 2 * Math.max(parent.SafeArea.margins.top, parent.SafeArea.margins.bottom)
    height: Math.min(implicitHeight, Math.max(0, safeHeight - 32))

    background: Rectangle { color: control.palette.window; radius: 8 }
    contentItem: ScrollView {
        id: scroll
        implicitHeight: body.implicitHeight
        contentWidth: availableWidth
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ColumnLayout {
            id: body
            width: scroll.availableWidth
        }
    }
}
