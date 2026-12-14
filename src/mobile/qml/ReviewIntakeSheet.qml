pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SubmitDialog {
    id: root
    required property var intake
    readonly property bool compact: safeHeight < 420
    width: Math.min(compact ? 680 : 460, safeWidth - (bottomAligned ? 0 : 24))
    topPadding: compact ? 4 : 16
    bottomPadding: compact ? 4 : 12
    sheet: true
    modal: true
    focus: true
    parent: Overlay.overlay
    closePolicy: Popup.CloseOnEscape
    title: compact ? "" : intake.importing ? qsTranslate("ReviewIntakeDialog","Continue review")
                            : qsTranslate("ReviewIntakeDialog","Load revisions")
    onRejected: intake.discard()
    onSubmitRequested: intake.apply()
    Connections {
        target: root.intake
        function onReady() { root.open() }
        function onChanged() { if (!root.intake.pending) root.close() }
    }
    Label {
        visible: !root.compact
        textFormat: Text.PlainText
        text: root.intake.title
        Layout.fillWidth: true
        elide: Text.ElideMiddle
    }
    Label {
        visible: root.compact
        font.bold: true
        text: root.intake.error || root.intake.summary
        Layout.fillWidth: true
        wrapMode: Text.Wrap
    }
    TabBar {
        visible: !root.intake.importing
        Layout.fillWidth: true
        currentIndex: root.intake.patch ? 1 : 0
        TabButton {
            text: qsTranslate("ReviewIntakeDialog","Full set")
            onClicked: root.intake.patch = false
        }
        TabButton {
            text: qsTranslate("ReviewIntakeDialog","Patch")
            onClicked: root.intake.patch = true
        }
    }
    Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: root.intake.importing ? qsTranslate("ReviewIntakeDialog","Replace local checks and issues. A recovery copy will be kept.")
              : root.intake.patch ? qsTranslate("ReviewIntakeDialog","Only matching pages will be replaced.")
              : qsTranslate("ReviewIntakeDialog","Omitted images will be marked missing. The old record is kept.")
    }
    Label {
        visible: !root.compact
        font.bold: true
        wrapMode: Text.Wrap
        text: root.intake.error || root.intake.summary
        Layout.fillWidth: true
    }
    ListView {
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(count * 58, root.safeHeight * 0.38)
        Layout.minimumHeight: Layout.preferredHeight
        clip: true
        model: root.intake.changes
        ScrollBar.vertical: ScrollBar {}
        delegate: RowLayout {
            id: row
            required property var modelData
            width: ListView.view.width - 12
            height: 58
            spacing: 12
            Label {
                text: row.modelData.kind
                font.bold: true
                color: row.modelData.missing ? (palette.base.hslLightness > 0.5 ? "#aa2424" : "#ff9999") : palette.highlight
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Label {
                    text: row.modelData.name
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    elide: Text.ElideMiddle
                }
                Label {
                    text: row.modelData.detail
                    visible: text.length > 0
                    font.pixelSize: 13
                    opacity: 0.8
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }
            }
        }
    }
    footer: DialogButtonBox {
        standardButtons: Dialog.Cancel
        PrimaryButton {
            objectName: "applyRevision"
            text: root.intake.importing ? qsTranslate("ReviewIntakeDialog","Continue review")
                                        : qsTranslate("ReviewIntakeDialog","Load and recheck")
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            enabled: !root.intake.error
            onClicked: root.submitRequested()
        }
    }
}
