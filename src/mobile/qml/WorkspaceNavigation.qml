pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

RowLayout {
    id: root
    required property int current
    required property bool wide
    required property bool compact
    signal navigate(int destination)
    spacing: 0

    component Destination: ToolButton {
        required property int destination
        required property string glyph
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.minimumHeight: 48
        Layout.minimumWidth: 48
        checked: root.current === destination
        focusPolicy: Qt.NoFocus
        Accessible.name: text
        icon.source: "qrc:/icons/" + glyph + ".svg"
        icon.width: 21
        icon.height: 21
        font.pixelSize: 13
        padding: 5
        spacing: 4
        display: root.compact ? AbstractButton.IconOnly : root.wide ? AbstractButton.TextBesideIcon : AbstractButton.TextUnderIcon
        ToolTip.text: text
        ToolTip.visible: hovered && root.compact
        icon.color: checked ? palette.highlight : palette.buttonText
        onClicked: root.navigate(destination)
        Rectangle {
            visible: parent.checked
            color: parent.palette.highlight
            width: parent.width - 16
            anchors.horizontalCenter: parent.horizontalCenter
            height: 2
            y: root.wide ? parent.height - height : 0
        }
    }

    Destination {
        visible: !root.wide
        destination: 0
        glyph: "images"
        text: qsTranslate("Main", "Image")
    }
    Destination {
        destination: 1
        glyph: "tags"
        text: qsTranslate("Main", "Labels")
    }
    Destination {
        objectName: "navigateSearch"
        destination: 2
        glyph: "search"
        text: qsTr("Find")
    }
    Destination {
        objectName: "navigateReview"
        destination: 3
        glyph: "messages-square"
        text: qsTranslate("Main", "Review")
    }
}
