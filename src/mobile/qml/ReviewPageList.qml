import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollDialog {
    id: root
    required property var session
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(480, safeWidth - 24)
    height: Math.min(640, safeHeight - 24, 210 + session.pageCount * 80)
    title: qsTranslate("ReviewPageSidebar", "All pages")
    modal: true
    standardButtons: Dialog.Close
    onOpened: pages.positionViewAtIndex(session.visibleIndex, ListView.Center)
    contentItem: ColumnLayout {
        Label {
            text: root.session.summary
            Layout.fillWidth: true
            wrapMode: Text.Wrap
        }
        CheckBox {
            visible: root.session.recheckCount > 0
            text: qsTranslate("ReviewPageSidebar","Recheck (%1)").arg(root.session.recheckCount)
            checked: root.session.recheckOnly
            onToggled: root.session.recheckOnly = checked
        }
        ListView {
            id: pages
            objectName: "reviewPageList"
            Layout.fillHeight: true
            Layout.preferredHeight: 1
            Layout.fillWidth: true
            clip: true
            currentIndex: root.session.visibleIndex
            model: root.session.pages
            ScrollBar.vertical: ScrollBar {}
            delegate: ItemDelegate {
                id: row
                required property int index
                required property int sourceRow
                required property string pageName
                required property string description
                required property bool paired
                required property bool unreadable
                objectName: "reviewRow" + index
                width: ListView.view.width
                highlighted: ListView.isCurrentItem
                Accessible.name: description
                contentItem: RowLayout {
                    ToolButton {
                        icon.source: "qrc:/icons/" + (row.unreadable ? "triangle-alert" : row.paired ? "link-2" : "unlink-2") + ".svg"
                        icon.color: row.highlighted ? root.palette.highlight : root.palette.windowText
                        icon.width: 18
                        icon.height: 18
                        padding: 0
                        Layout.preferredWidth: 24
                        focusPolicy: Qt.NoFocus
                        enabled: false
                        opacity: 1
                        Accessible.ignored: true
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 4
                        Label {
                            Layout.fillWidth: true
                            font.bold: row.highlighted
                            textFormat: Text.PlainText
                            elide: Text.ElideMiddle
                            text: (row.sourceRow + 1) + "   " + row.pageName
                        }
                        Label {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            text: row.description
                            textFormat: Text.PlainText
                            font.pixelSize: 13
                            wrapMode: Text.Wrap
                            opacity: 0.8
                        }
                    }
                }
                onClicked: {
                    if (sourceRow !== root.session.index)
                        root.session.navigate(sourceRow);
                    root.close();
                }
            }
        }
    }
}
