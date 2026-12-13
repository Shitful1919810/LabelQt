import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property var document
    readonly property alias count: list.count
    required property bool compact
    signal selected(string key)
    signal groupsRequested()
    signal addGroupRequested()
    spacing: 0
    RowLayout {
        visible: !root.compact
        Layout.fillWidth: true
        Layout.leftMargin: 12
        Label {
            text: qsTranslate("Main", "Labels") + "   " + list.count
            font.bold: true
            Layout.fillWidth: true
            elide: Text.ElideRight
        }
        IconButton {
            iconName: "filter"
            display: AbstractButton.TextBesideIcon
            implicitWidth: Math.min(144, implicitContentWidth + 18)
            text: qsTranslate("Main", "Groups")
            icon.color: root.document.visibleGroups.length < root.document.groups.length ? palette.highlight : palette.buttonText
            onClicked: root.groupsRequested()
        }
        IconButton {
            iconName: "plus"
            text: qsTranslate("Main", "New group")
            onClicked: root.addGroupRequested()
        }
    }
    ListView {
        id: list
        objectName: "projectLabels"
        currentIndex: root.document.selectedRow
        highlightMoveDuration: 0
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 0
        clip: true
        model: root.document.labels
        ScrollBar.vertical: ScrollBar {}
        delegate: ItemDelegate {
            required property string labelKey
            required property string labelText
            required property string groupName
            required property color markerColor
            required property int markerNumber
            required property bool markerSquare
            width: ListView.view.width
            id: row
            highlighted: labelKey === root.document.selectedLabel
            Rectangle {
                anchors.fill: parent
                color: row.highlighted ? row.palette.highlight : "transparent"
                opacity: 0.12
                z: -1
            }
            Rectangle {
                height: parent.height
                width: 3
                visible: row.highlighted
                color: row.palette.highlight
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: row.palette.mid
                opacity: 0.28
            }
            onClicked: root.selected(labelKey)
            contentItem: RowLayout {
                spacing: 12
                Item {
                    // Preserve the list's touch target independently of the outline.
                    implicitWidth: Math.max(26, number.implicitWidth + 10)
                    implicitHeight: 26
                    Rectangle {
                        anchors.centerIn: parent
                        width: Math.max(height, number.implicitWidth + 6)
                        height: number.implicitHeight + 4
                        color: "transparent"
                        border.color: row.markerColor
                        border.width: 1.5
                        radius: row.markerSquare ? 3 : height / 2
                        Label {
                            id: number
                            anchors.centerIn: parent
                            font.pixelSize: 13
                            color: row.palette.text
                            text: row.markerNumber
                        }
                    }
                }
                Label { visible: labelText.trim().length > 0; text: labelText; textFormat: Text.PlainText; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight; Layout.fillWidth: true }
                Label {
                    visible: labelText.trim().length === 0
                    text: qsTranslate("Main", "Empty label")
                    font.bold: true
                    padding: 4
                    background: Rectangle { color: "transparent"; border.color: palette.mid; radius: 3 }
                }
                Item { visible: labelText.trim().length === 0; Layout.fillWidth: true }
                Label {
                    text: groupName
                    textFormat: Text.PlainText
                    Layout.maximumWidth: list.width * 0.3
                    elide: Text.ElideMiddle
                    color: palette.placeholderText
                    font.pixelSize: 13
                }
            }
        }
    }
}
