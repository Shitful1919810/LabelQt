import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: control
    default property alias bodyData: body.data
    property bool sheet: false
    parent: Overlay.overlay
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    // Insets are asymmetric (notably the IME and landscape cutouts). Place the dialog
    // inside the remaining rectangle, not at the center of the unoccluded window.
    readonly property real safeWidth: Math.max(0, parent.width - parent.SafeArea.margins.left - parent.SafeArea.margins.right)
    readonly property real safeHeight: Math.max(0, parent.height - parent.SafeArea.margins.top - parent.SafeArea.margins.bottom)
    readonly property bool bottomAligned: sheet && safeWidth < 600 && parent.height > parent.width
    readonly property bool lowHeight: safeHeight < 360
    width: Math.max(0, Math.min(460, safeWidth - (bottomAligned ? 0 : 32)))
    height: Math.min(implicitHeight, Math.max(0, safeHeight - (lowHeight ? 8 : 32)))
    x: parent.SafeArea.margins.left + (safeWidth - width) / 2
    y: parent.SafeArea.margins.top + (safeHeight - height) * (bottomAligned ? 1 : 0.5)
    topPadding: lowHeight ? 4 : 16
    bottomPadding: lowHeight ? 4 : 16
    header: Label {
        text: control.title
        textFormat: Text.PlainText
        visible: text.length > 0 && control.safeHeight >= 240
        padding: control.lowHeight ? 8 : 20
        bottomPadding: 0
        font.pixelSize: control.lowHeight ? 17 : 21
        font.bold: true
        elide: Text.ElideRight
    }

    background: Rectangle { color: control.Material.dialogColor; radius: 8 }
    contentItem: ScrollView {
        id: scroll
        implicitHeight: body.implicitHeight
        readonly property Item editor: {
            if (!control.visible) return null;
            const item = scroll.Window.activeFocusItem;
            if (item instanceof TextArea || item instanceof TextField) {
                for (let ancestor = item.parent; ancestor; ancestor = ancestor.parent)
                    if (ancestor === body) return item;
            }
            return null;
        }
        // Run after the keyboard resize and text reflow. Do not fight manual scrolling.
        function revealCursor() {
            if (!editor || availableHeight <= 0) return;
            const rect = editor.cursorRectangle;
            const origin = editor.mapToItem(body, 0, 0).y;
            const fits = editor.height <= availableHeight;
            const top = origin + (fits ? 0 : rect.y - 6);
            const end = origin + (fits ? editor.height : rect.y + rect.height + 6);
            const flick = contentItem;
            const y = Math.min(top, Math.max(flick.contentY, end - availableHeight));
            flick.contentY = Math.max(0, Math.min(y, body.height - availableHeight));
        }
        onEditorChanged: Qt.callLater(revealCursor)
        onAvailableHeightChanged: Qt.callLater(revealCursor)
        onContentHeightChanged: Qt.callLater(revealCursor)
        Connections {
            target: scroll.editor
            function onCursorRectangleChanged() { Qt.callLater(scroll.revealCursor) }
        }
        contentWidth: availableWidth
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ColumnLayout {
            id: body
            width: scroll.availableWidth
        }
    }
}
