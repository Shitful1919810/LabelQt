import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollDialog {
    id: root
    required property var review
    required property var workspaces
    required property var controller
    readonly property bool busy: controller.busy
    signal importRequested()
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(safeWidth - 24, 480)
    title: qsTr("Image sources")
    modal: true
    standardButtons: Dialog.Close
    onOpened: if (!controller.busy) controller.clearMessage()
    property string removalKey
    property string removalTitle
    Label {
        text: root.review.session.summary
        visible: text.length > 0
        Layout.fillWidth: true
        wrapMode: Text.Wrap
    }
    Label {
        Layout.fillWidth: true
        text: root.controller.message
        visible: text.length > 0
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }
    component SourcePicker: ColumnLayout {
        id: picker
        required property bool original
        Layout.fillWidth: true
        Layout.topMargin: 8
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Label {
                text: picker.original ? qsTr("A  Original") : qsTr("B  Result")
                font.bold: true
                Layout.alignment: Qt.AlignTop
            }
            Label {
                objectName: picker.original ? "reviewOriginalTitle" : "reviewResultTitle"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredWidth: 1
                horizontalAlignment: Text.AlignRight
                text: picker.original ? root.review.session.originalTitle : root.review.session.resultTitle
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
        }
        ComboBox {
            objectName: picker.original ? "reviewOriginalWorkspace" : "reviewWorkspace"
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            enabled: !root.busy && count > 0
            model: root.workspaces
            textRole: "workspaceTitle"
            valueRole: "workspaceKey"
            displayText: qsTranslate("Main","Local projects")
            onActivated: {
                root.review.chooseWorkspace(currentValue,picker.original)
                root.close()
            }
        }
        ComboBox {
            objectName: picker.original ? "reviewOriginalPack" : "reviewResultPack"
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            visible: count > 0
            enabled: !root.busy
            model: root.review.packs
            textRole: "title"
            valueRole: "key"
            displayText: qsTr("Image packs")
            onActivated: {
                root.review.choosePack(currentValue,picker.original)
                root.close()
            }
        }
    }
    SourcePicker { original: true }
    SourcePicker { original: false }
    Button {
        Layout.fillWidth: true
        flat: true
        enabled: !root.busy
        text: qsTr("Import archive")
        onClicked: root.importRequested()
    }
    ComboBox {
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        visible: count > 0
        enabled: !root.busy && !root.review.session.loading
        model: root.review.packs
        textRole: "title"
        valueRole: "key"
        displayText: qsTr("Remove image pack...")
        onActivated: {
            root.removalKey = currentValue
            root.removalTitle = currentText
            confirm.open()
        }
    }
    SubmitDialog {
        id: confirm
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: root.width
        modal: true
        title: qsTr("Remove image pack...")
        Label {
            text: qsTr("Remove the local image pack %1? Pairing records and projects will be kept.").arg(root.removalTitle)
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        onSubmitRequested: {
            root.review.removePack(root.removalKey)
            accept()
            root.close()
        }
    }
}
