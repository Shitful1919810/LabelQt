import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SubmitDialog {
    id: root
    required property var session
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(safeWidth - 24, 500)
    modal: true
    title: qsTranslate("ImageReviewWindow","Pairing")
    readonly property int limit: sequence.checked && sequence.enabled ? quantity.value : 1
    onOpened: {
        sequence.checked = false
        choices.currentIndex = session.candidate + 1
    }
    onSubmitRequested: {
        if (session.assign(choices.currentIndex - 1, limit)) accept()
    }
    RowLayout {
        Layout.fillWidth: true
        Label {
            Layout.fillWidth: true
            text: root.session.summary
            wrapMode: Text.Wrap
        }
        IconButton {
            iconName: "undo-2"
            text: qsTranslate("ImageReviewWindow","Undo review edit")
            enabled: root.session.canUndo
            onClicked: { root.session.undo(); root.close() }
        }
        IconButton {
            iconName: "redo-2"
            text: qsTranslate("ImageReviewWindow","Redo review edit")
            enabled: root.session.canRedo
            onClicked: { root.session.redo(); root.close() }
        }
    }
    Label {
        Layout.fillWidth: true
        text: root.session.choosingOriginal ? qsTranslate("ImageReviewWindow","Choose original") : qsTranslate("ImageReviewWindow","Choose result")
        wrapMode: Text.Wrap
    }
    ComboBox {
        id: choices
        objectName: "reviewCandidates"
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        model: root.visible ? [qsTranslate("ImageReviewWindow","Unpair")].concat(root.session.candidates.slice()) : []
    }
    RowLayout {
        Layout.fillWidth: true
        visible: root.visible && choices.currentIndex > 0
        Repeater {
            model: 2
            delegate: Image {
                required property int index
                Layout.preferredHeight: 112
                Layout.preferredWidth: 1
                Layout.fillWidth: true
                source: root.visible && choices.currentIndex > 0 ? root.session.previewSource(index === 0, choices.currentIndex - 1) : ""
                asynchronous: true
                autoTransform: true
                cache: false
                fillMode: Image.PreserveAspectFit
                sourceSize: Qt.size(256,256)
            }
        }
    }
    CheckBox {
        id: sequence
        enabled: quantity.to > 1
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        text: qsTranslate("ImageReviewWindow","Continue in order until the next manual pair")
        contentItem: Label {
            text: sequence.text
            leftPadding: sequence.indicator.width + sequence.spacing
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.Wrap
        }
    }
    SpinBox {
        id: quantity
        visible: sequence.enabled && sequence.checked
        Layout.fillWidth: true
        from: 1
        to: root.session.maximumCount(choices.currentIndex - 1)
        onToChanged: value = to
        editable: true
    }
    Label {
        Layout.fillWidth: true
        visible: text.length > 0
        textFormat: Text.PlainText
        text: root.session.error
        wrapMode: Text.Wrap
    }
    Label {
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: root.visible ? root.session.preview(choices.currentIndex - 1, root.limit) : ""
    }
}
