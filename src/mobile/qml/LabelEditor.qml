import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Frame {
    id: root
    required property var document
    required property int count
    required property bool shortScreen
    required property bool showActions
    required property real preferredEditorHeight
    readonly property bool editing: editor.activeFocus
    signal locateRequested()
    signal adjacentRequested(int offset)
    signal deleteRequested()
    signal groupRequested(string group)

    function select(start, end) {
        editor.select(start, end)
    }

    background: Rectangle {
        color: root.palette.window
        Rectangle { width: parent.width; height: 1; color: root.palette.mid; opacity: 0.45 }
    }
    padding: root.shortScreen ? 3 : 8
    ColumnLayout {
        anchors.fill: parent
        RowLayout {
            visible: root.showActions
            spacing: 2
            IconButton {
                objectName: "focusMarkerButton"
                iconName: "locate-fixed"
                text: qsTranslate("Main", "Locate marker")
                onClicked: root.locateRequested()
            }
            Label {
                visible: root.width >= 340 && root.document.selectedRow >= 0
                text: "#" + (root.document.selectedRow + 1)
                font.bold: true
            }
            ComboBox {
                Layout.minimumWidth: 48
                Layout.fillWidth: true
                model: root.document.groups
                currentIndex: model.indexOf(root.document.selectedGroup)
                onActivated: root.groupRequested(currentText)
            }
            IconButton {
                iconName: "chevron-up"
                text: qsTranslate("ImageReviewWindow", "Previous label")
                enabled: root.document.selectedRow > 0
                onClicked: root.adjacentRequested(-1)
            }
            IconButton {
                iconName: "chevron-down"
                text: qsTranslate("ImageReviewWindow", "Next label")
                enabled: root.document.selectedRow >= 0 && root.document.selectedRow + 1 < root.count
                onClicked: root.adjacentRequested(1)
            }
            IconButton { iconName: "trash-2"; text: qsTranslate("Main", "Delete label"); onClicked: root.deleteRequested() }
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: root.preferredEditorHeight
            Layout.maximumHeight: Layout.preferredHeight
            clip: true
            TextArea {
                id: editor
                objectName: "labelTextEditor"
                wrapMode: TextEdit.Wrap
                selectByMouse: true
                persistentSelection: true
                text: root.document.textDraft
                onTextChanged: if (activeFocus && !inputMethodComposing) root.document.updateText(text)
                onInputMethodComposingChanged: if (!inputMethodComposing && activeFocus) root.document.updateText(text)
                onActiveFocusChanged: if (!activeFocus) { root.document.updateText(text); root.document.commitText() }
            }
        }
    }
}
