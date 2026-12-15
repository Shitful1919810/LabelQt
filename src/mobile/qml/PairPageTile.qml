pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

ItemDelegate {
    id: tile
    required property var draft
    required property bool original
    required property int page
    readonly property string file: page >= 0 ? draft.name(original, page) : ""
    readonly property color warning: Material.theme === Material.Dark ? "#ffd18a" : "#875400"
    padding: 3
    implicitHeight: 120
    implicitWidth: 100
    text: page < 0 ? (original ? qsTranslate("Pairing", "+ Choose original") : qsTranslate("Pairing", "+ Choose result")) : file
    Accessible.name: text
    contentItem: Column {
        spacing: 3
        Image {
            id: thumb
            width: parent.width
            height: Math.max(0, parent.height - caption.implicitHeight - 3)
            source: tile.visible && tile.page >= 0 ? tile.draft.source(tile.original, tile.page) : ""
            asynchronous: true
            sourceSize: Qt.size(300, 400)
            fillMode: Image.PreserveAspectFit
            Rectangle {
                anchors.centerIn: parent
                width: Math.min(parent.width, parent.height * 0.8)
                height: parent.height
                color: Qt.alpha(tile.warning, 0.04)
                border.color: Qt.alpha(tile.warning, 0.4)
                radius: 4
                visible: tile.page < 0 || thumb.status === Image.Error || thumb.status === Image.Null
                Label {
                    anchors.centerIn: parent
                    color: tile.warning
                    text: tile.page < 0 ? "+" : "!"
                    font.pixelSize: 24
                }
            }
        }
        Label {
            id: caption
            width: parent.width
            textFormat: Text.PlainText
            horizontalAlignment: Text.AlignHCenter
            text: tile.text
            color: tile.page < 0 ? tile.warning : tile.Material.foreground
            font.pixelSize: 13
            elide: Text.ElideMiddle
        }
    }
}
