import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollDialog {
    id: root
    objectName: "incomingDialog"
    required property var controller
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(safeWidth - 24, 440)
    modal: true
    standardButtons: Dialog.Cancel
    title: qsTr("Import as")
    property bool forReview: false
    property bool confirmed: false

    function prompt() {
        if (!visible && controller.incomingName.length) {
            confirmed = false
            open()
        }
    }
    Component.onCompleted: Qt.callLater(prompt)
    Connections {
        target: root.controller
        function onIncomingChanged() { Qt.callLater(root.prompt) }
    }
    onClosed: controller.resolveIncoming(confirmed, forReview)
    Label {
        text: root.controller.incomingName
        textFormat: Text.PlainText
        Layout.fillWidth: true
        wrapMode: Text.Wrap
    }
    Button {
        Layout.fillWidth: true
        objectName: "incomingProject"
        text: qsTr("Translation project")
        onClicked: { root.forReview = false; root.confirmed = true; root.accept() }
    }
    Button {
        Layout.fillWidth: true
        text: qsTr("Image pack for review")
        onClicked: { root.forReview = true; root.confirmed = true; root.accept() }
    }
}
